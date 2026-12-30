#ifndef SANDBOXING_FILES_H
#define SANDBOXING_FILES_H

// Writes content to an existing file, in a single write(2) call: files such as
// /proc/<pid>/uid_map accept only one. Doesn't create or truncate the file.
// On failure, prints the error and returns false.
[[nodiscard]]
bool write_file(const char* path, const char* content);

#endif  // SANDBOXING_FILES_H
