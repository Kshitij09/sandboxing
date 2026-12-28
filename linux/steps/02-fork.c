// Run another program in a forked child and wait for it, /bin/sh by default.
// https://ksh.fyi/blogs/linux-sandbox-fork-wait/

#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

// Exit statuses when the command can't be run, same as env(1) and shells.
// (Not EXIT_*: names starting with E + uppercase are reserved for errno.h.)
static constexpr int STATUS_CANNOT_RUN = 126;  // found, but exec failed
static constexpr int STATUS_NOT_FOUND = 127;   // no such command

static void warne(const char* label) {
  const int err = errno;
  fprintf(stderr, "%s: %s (%s): %s\n", program_invocation_short_name, label,
          strerrorname_np(err), strerror(err));
}

[[noreturn]]
static void die(const int code, const char* label) {
  warne(label);
  exit(code);
}

static int child_main(char* const* argv) {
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

  const pid_t child_pid = fork();
  if (child_pid == -1) {
    die(EXIT_FAILURE, "fork");
  }
  if (child_pid == 0) {
    _exit(child_main(exec_argv));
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
