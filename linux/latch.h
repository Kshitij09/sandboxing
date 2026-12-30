#ifndef SANDBOXING_LATCH_H
#define SANDBOXING_LATCH_H

// One-time gate between two processes: one waits until the other releases it.
//
// Call latch_init before clone or fork, so both processes get a copy. Then one
// calls latch_wait and the other latch_release, once each. Not for threads or
// CLONE_FILES: each side closes its own copy of the fds.
//
// Functions return false on failure, after printing the error.
struct latch {
  int read_fd;
  int write_fd;
};

[[nodiscard, gnu::nonnull]] bool latch_init(struct latch* latch);

// Blocks until the other side releases the latch. Returns false if it exited
// without releasing, so the caller must not continue.
[[nodiscard, gnu::nonnull]] bool latch_wait(struct latch* latch);

// Lets the waiting side continue. It's not a failure if that side is already
// gone.
[[nodiscard, gnu::nonnull]] bool latch_release(struct latch* latch);

#endif  // SANDBOXING_LATCH_H
