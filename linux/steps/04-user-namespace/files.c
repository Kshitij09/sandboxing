#include "files.h"

#include <err.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include "errors.h"

bool write_file(const char* path, const char* content) {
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
