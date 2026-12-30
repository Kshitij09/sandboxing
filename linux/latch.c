#define _GNU_SOURCE
#include "latch.h"

#include <err.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>

#include "errors.h"

static constexpr char READY = '1';

bool latch_init(struct latch* latch) {
  int fd[2];
  if (pipe(fd) == -1) {
    warne("pipe");
    return false;
  }
  latch->read_fd = fd[0];
  latch->write_fd = fd[1];
  return true;
}

// Closes *fd and marks it closed, so using it again fails with EBADF instead of
// touching a file that has reused the number.
static bool close_fd(int* fd) {
  const int result = close(*fd);
  *fd = -1;
  return result == 0;
}

static bool close_read(struct latch* latch) {
  return close_fd(&latch->read_fd);
}

static bool close_write(struct latch* latch) {
  return close_fd(&latch->write_fd);
}

bool latch_wait(struct latch* latch) {
  // This side has a copy of the write end too. While it's open, the read below
  // can't see the other side exit, and would wait forever.
  if (!close_write(latch)) {
    warne("latch_wait: close_write");
    return false;
  }

  char msg;
  ssize_t bytes_read = read(latch->read_fd, &msg, 1);
  if (bytes_read == -1) {
    warne("latch_wait: read");
    return false;
  }

  if (bytes_read != 1) {  // 0: every write end is closed
    warnx("latch_wait: other side exited without releasing");
    return false;
  }

  if (msg != READY) {
    warnx("latch_wait: unexpected message '%c'", msg);
    return false;
  }

  if (!close_read(latch)) {
    warne("latch_wait: close_read");
    return false;
  }

  return true;
}

bool latch_release(struct latch* latch) {
  // While this side can still read, a write never fails with EPIPE.
  if (!close_read(latch)) {
    warne("latch_release: close_read");
    return false;
  }

  // If the waiting side is gone, get EPIPE from write rather than be killed by
  // SIGPIPE.
  const sighandler_t sigpipe_old = signal(SIGPIPE, SIG_IGN);
  auto const written = write(latch->write_fd, &READY, 1);
  const int err = errno;
  signal(SIGPIPE, sigpipe_old);
  if (!close_write(latch)) {
    warne("latch_release: close_write");
    return false;
  }
  errno = err;

  if (written == -1 && err == EPIPE) {
    return true;  // nobody left to read it
  }
  if (written == -1) {
    warne("latch_release");
    return false;
  }

  if (written != 1) {
    warnx("latch_release: short write to pipe");
    return false;
  }

  return true;
}
