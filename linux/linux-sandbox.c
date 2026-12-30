#define _GNU_SOURCE
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/limits.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

// Exit statuses when the command can't be run, same as env(1) and shells.
// (Not EXIT_*: names starting with E + uppercase are reserved for errno.h.)
static constexpr int STATUS_CANNOT_RUN = 126;  // found, but exec failed
static constexpr int STATUS_NOT_FOUND = 127;   // no such command
static constexpr size_t STACK_SIZE = 1024 * 1024;

[[gnu::format(printf, 1, 2)]]
static void warne(const char* fmt, ...) {
  const int err = errno;
  fprintf(stderr, "%s: ", program_invocation_short_name);
  va_list ap;
  va_start(ap);
  vfprintf(stderr, fmt, ap);
  va_end(ap);
  fprintf(stderr, " (%s): %s\n", strerrorname_np(err), strerror(err));
}

[[noreturn]]
static void die(const int code, const char* label) {
  warne("%s", label);
  exit(code);
}

struct child_args {
  char* const* argv;
  int ready_pipe[2];
};

static int child_main(void* arg) {
  struct child_args* args = arg;

  // clone copied the fd table, so the child holds the write end too. Close it,
  // or the read below would wait forever for a writer that is the child itself.
  close(args->ready_pipe[1]);

  // Blocks until the parent sends the ready byte. EOF (0) means it closed its
  // end without sending one: it failed or died, so the command must not run.
  char ready;
  ssize_t bytes_read = read(args->ready_pipe[0], &ready, 1);
  if (bytes_read == -1) {
    warne("read from pipe");
    return EXIT_FAILURE;
  }
  if (bytes_read != 1 || ready != '1') {
    warnx("parent failed before sandbox was ready");
    return EXIT_FAILURE;
  }
  close(args->ready_pipe[0]);

  char* const* argv = args->argv;
  execvp(argv[0], argv);

  // Only reached if execvp failed. Read errno before warne can change it.
  const int code = errno == ENOENT ? STATUS_NOT_FOUND : STATUS_CANNOT_RUN;
  warne("execvp");
  return code;
}

[[nodiscard]]
static bool write_file(const char* path, const char* content) {
  const int fd = open(path, O_WRONLY | O_CLOEXEC);
  if (fd == -1) {
    warne("open %s", path);
    return false;
  }

  const ssize_t length = (ssize_t)strlen(content);
  const ssize_t written = write(fd, content, length);
  if (written == -1) {
    warne("write %s", path);
    close(fd);
    return false;
  }
  if (written != length) {
    // Not an error to write(2), so errno isn't set.
    warnx("short write to %s: %zd of %zd bytes", path, written, length);
    close(fd);
    return false;
  }

  if (close(fd) == -1) {
    warne("close %s", path);
    return false;
  }
  return true;
}

// Tells the child to go. Returns false if the write failed. A child that is
// already dead doesn't count as a failure.
[[nodiscard]]
static bool write_ready(const int fd) {
  auto const written = write(fd, "1", 1);

  if (written == -1 && errno == EPIPE) {
    return true;  // nobody left to read it
  }
  if (written == -1) {
    warne("write ready");
    return false;
  }

  if (written != 1) {
    warnx("short write to ready pipe");
    return false;
  }

  return true;
}

// Waits for the child to end. Returns the exit code to pass on: the command's
// own, 128 + signal if it was killed, or EXIT_FAILURE if waiting failed.
static int wait_child(const pid_t pid) {
  int wstatus;
  if (waitpid(pid, &wstatus, 0) == -1) {
    warne("waitpid");
    return EXIT_FAILURE;
  }
  if (WIFEXITED(wstatus)) {
    const int code = WEXITSTATUS(wstatus);
    return code;
  }

  if (WIFSIGNALED(wstatus)) {
    return 128 + WTERMSIG(wstatus);
  }
  // With options 0, waitpid only reports exited or signaled, so this is
  // unexpected. Report failure rather than guess.
  warnx("unexpected wait status %#x", (unsigned)wstatus);

  return EXIT_FAILURE;
}

int main(const int argc, char* const argv[]) {
  char sh[] = "/bin/sh";
  char* const default_argv[] = {sh, nullptr};
  char* const* exec_argv = argc < 2 ? default_argv : argv + 1;
  // arm64 needs a 16-byte aligned stack pointer.
  static alignas(16) char child_stack[STACK_SIZE];

  struct child_args args = {.argv = exec_argv};
  if (pipe(args.ready_pipe) == -1) {
    die(EXIT_FAILURE, "pipe");
  }

  // No CLONE_FILES, so the child gets its own copy of the fd table: from here
  // on, each process has to close its own pipe ends.
  const pid_t child_pid = clone(child_main, child_stack + STACK_SIZE,
                                CLONE_NEWUSER | SIGCHLD, &args);
  if (child_pid == -1) {
    die(EXIT_FAILURE, "clone");
  }
  // Only the child reads from the pipe.
  close(args.ready_pipe[0]);

  // If the child is already dead, let write fail with EPIPE instead of SIGPIPE
  // killing us. Must come after clone: an ignored signal is inherited, even
  // through exec, so the command would start with SIGPIPE ignored too.
  signal(SIGPIPE, SIG_IGN);

  constexpr size_t MAPPING_SIZE = 100;
  char mapping[MAPPING_SIZE];
  char mapping_filepath[PATH_MAX];

  // Add zero mapping to uid_map
  snprintf(mapping, MAPPING_SIZE, "0 %u 1", getuid());
  snprintf(mapping_filepath, PATH_MAX, "/proc/%d/uid_map", child_pid);
  if (!write_file(mapping_filepath, mapping)) {
    exit(EXIT_FAILURE);
  }

  // deny setgroups for child
  snprintf(mapping_filepath, PATH_MAX, "/proc/%d/setgroups", child_pid);
  if (!write_file(mapping_filepath, "deny")) {
    exit(EXIT_FAILURE);
  }

  // Add zero mapping to gid_map
  snprintf(mapping, MAPPING_SIZE, "0 %u 1", getgid());
  snprintf(mapping_filepath, PATH_MAX, "/proc/%d/gid_map", child_pid);
  if (!write_file(mapping_filepath, mapping)) {
    exit(EXIT_FAILURE);
  }

  // If the child is already dead, carry on: waitpid below says how it died.
  if (!write_ready(args.ready_pipe[1])) {
    exit(EXIT_FAILURE);
  }
  // The ready byte already told the child to go. Nothing more to send.
  if (close(args.ready_pipe[1]) == -1) {
    die(EXIT_FAILURE, "close ready pipe");
  }

  exit(wait_child(child_pid));
}
