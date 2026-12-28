// Become another program with exec, /bin/sh by default.
// https://ksh.fyi/blogs/linux-sandbox-exec/

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

// Exit statuses when the command can't be run, same as env(1) and shells.
// (Not EXIT_*: names starting with E + uppercase are reserved for errno.h.)
static constexpr int STATUS_CANNOT_RUN = 126;  // found, but exec failed
static constexpr int STATUS_NOT_FOUND = 127;   // no such command

int main(const int argc, char* const argv[]) {
  char sh[] = "/bin/sh";
  char* const default_argv[] = {sh, nullptr};
  char* const* exec_argv = argc < 2 ? default_argv : argv + 1;

  execvp(exec_argv[0], exec_argv);

  // Only reached if execvp failed. Read errno before perror can change it.
  int exit_code = errno == ENOENT ? STATUS_NOT_FOUND : STATUS_CANNOT_RUN;
  perror("execvp");
  exit(exit_code);
}
