#define _GNU_SOURCE
#include "errors.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void warne(const char* fmt, ...) {
  const int err = errno;
  fprintf(stderr, "%s: ", program_invocation_short_name);
  va_list ap;
  va_start(ap);
  vfprintf(stderr, fmt, ap);
  va_end(ap);
  fprintf(stderr, " (%s): %s\n", strerrorname_np(err), strerror(err));
}

void die(const int code, const char* label) {
  warne("%s", label);
  exit(code);
}
