#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

// Exit statuses when the command can't be run, same as env(1) and shells.
// (Not EXIT_*: names starting with E + uppercase are reserved for errno.h.)
static constexpr int STATUS_CANNOT_RUN = 126;  // found, but exec failed
static constexpr int STATUS_NOT_FOUND = 127;   // no such command

int main(const int argc, char* const argv[]) {
  char sh[] = "/bin/sh";
  char* const default_argv[] = {sh, nullptr};
  char* const* exec_argv = argc < 2 ? default_argv : argv + 1;

  const pid_t child_pid = fork();
  if (child_pid == -1) {
    perror("fork");
    exit(EXIT_FAILURE);
  }
  if (child_pid == 0) {
    execvp(exec_argv[0], exec_argv);

    // Only reached if execvp failed. Read errno before perror can change it.
    const int code = errno == ENOENT ? STATUS_NOT_FOUND : STATUS_CANNOT_RUN;
    perror("execvp");
    _exit(code);
  }

  int wstatus;
  if (waitpid(child_pid, &wstatus, 0) == -1) {
    perror("waitpid");
    exit(EXIT_FAILURE);
  }
  if (WIFEXITED(wstatus)) {
    int code = WEXITSTATUS(wstatus);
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
