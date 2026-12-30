#ifndef SANDBOXING_ERRORS_H
#define SANDBOXING_ERRORS_H

[[gnu::format(printf, 1, 2)]]
void warne(const char* fmt, ...);

[[noreturn]]
void die(int code, const char* label);

#endif  // SANDBOXING_ERRORS_H
