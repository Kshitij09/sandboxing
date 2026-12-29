#define _GNU_SOURCE
#include <err.h>
#include <errno.h>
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

  // Blocks until every write end is closed, then returns 0 (EOF).
  char ch;
  ssize_t bytes_read = read(args->ready_pipe[0], &ch, 1);
  if (bytes_read == -1) {
    warne("read from pipe");
    return EXIT_FAILURE;
  }
  if (bytes_read != 0) {
    warnx("unexpected data on ready pipe");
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
  const pid_t child_pid =
      clone(child_main, child_stack + STACK_SIZE, SIGCHLD, &args);
  if (child_pid == -1) {
    die(EXIT_FAILURE, "clone");
  }
  // Only the child reads from the pipe.
  close(args.ready_pipe[0]);

  // Last write end closed: the child's read returns and it goes on to exec.
  if (close(args.ready_pipe[1]) == -1) {
    die(EXIT_FAILURE, "close ready pipe");
  }

  int wstatus;
  if (waitpid(child_pid, &wstatus, 0) == -1) {
    die(EXIT_FAILURE, "waitpid");
  }
  if (WIFEXITED(wstatus)) {
    const int code = WEXITSTATUS(wstatus);
    exit(code);
  }

  if (WIFSIGNALED(wstatus)) {
    exit(128 + WTERMSIG(wstatus));
  }

  // With options 0, waitpid only reports exited or signaled, so this is
  // unexpected. Don't fall off main (that would report success).
  fprintf(stderr, "linux-sandbox: unexpected wait status %#x\n",
          (unsigned)wstatus);
  exit(EXIT_FAILURE);
}
