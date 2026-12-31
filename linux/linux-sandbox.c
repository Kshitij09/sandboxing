#define _GNU_SOURCE
#include <err.h>
#include <errno.h>
#include <linux/limits.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mount.h>
#include <sys/wait.h>
#include <unistd.h>

#include "errors.h"
#include "files.h"
#include "latch.h"

// Exit statuses when the command can't be run, same as env(1) and shells.
// (Not EXIT_*: names starting with E + uppercase are reserved for errno.h.)
static constexpr int STATUS_CANNOT_RUN = 126;  // found, but exec failed
static constexpr int STATUS_NOT_FOUND = 127;   // no such command
static constexpr size_t STACK_SIZE = 1024 * 1024;

struct child_args {
  char* const* argv;
  struct latch latch;
};

static int child_main(void* arg) {
  struct child_args* args = arg;

  if (!latch_wait(&args->latch)) {
    return EXIT_FAILURE;
  }

  // We're PID 1 here, but the inherited /proc/1 is the host's systemd. Mount
  // our own /proc, so tools like ps work.
  constexpr int proc_flags = MS_RELATIME | MS_NODEV | MS_NOSUID | MS_NOEXEC;
  if (mount(nullptr, "/proc", "proc", proc_flags, nullptr) == -1) {
    warne("mount");
    return EXIT_FAILURE;
  }

  char* const* argv = args->argv;
  execvp(argv[0], argv);

  // Only reached if execvp failed. Read errno before warne can change it.
  const int code = errno == ENOENT ? STATUS_NOT_FOUND : STATUS_CANNOT_RUN;
  warne("execvp");
  return code;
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
  if (!latch_init(&args.latch)) {
    exit(EXIT_FAILURE);
  }

  constexpr int flags = CLONE_NEWUSER | CLONE_NEWPID | CLONE_NEWNS | SIGCHLD;
  const pid_t child_pid =
      clone(child_main, child_stack + STACK_SIZE, flags, &args);
  if (child_pid == -1) {
    die(EXIT_FAILURE, "clone");
  }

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

  // If the child is already dead, carry on: wait_child reports how it died.
  if (!latch_release(&args.latch)) {
    exit(EXIT_FAILURE);
  }

  exit(wait_child(child_pid));
}
