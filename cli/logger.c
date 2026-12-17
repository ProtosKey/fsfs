#include "logger.h"
#include <errno.h> // IWYU pragma: keep
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void write_all(const char *message, size_t size, bool is_error) {
  size_t total_bytes = 0;
  ssize_t bytes_written = 0;
  while (true) {
    bytes_written = write(is_error ? STDERR_FILENO : STDOUT_FILENO,
                          message + total_bytes, size - total_bytes);
    if (bytes_written == -1) {
      if (errno == EINTR)
        continue;
      return;
    } else if (bytes_written == 0)
      return;
    else
      total_bytes += bytes_written;
    if (total_bytes == size)
      break;
  }
}

#define FSFS_NAME "fsfs"
#define LOG_BUF_SIZE 1024

static void log_message(const char *format, va_list argv, const char *prefix,
                        bool is_errno, bool is_error) {
  int check;
  int saved = errno;
  size_t offset = 0;
  char message[LOG_BUF_SIZE];

  if (prefix) {
    if ((check = snprintf(message, sizeof(message), "%s: %s: ", FSFS_NAME,
                          prefix)) < 0)
      return;
  } else if ((check = snprintf(message, sizeof(message), "%s: ", FSFS_NAME)) <
             0)
    return;
  offset = (size_t)check < sizeof(message) ? check : sizeof(message) - 1;

  if ((check = vsnprintf(message + offset, sizeof(message) - offset, format,
                         argv)) < 0)
    return;
  offset += (size_t)check < sizeof(message) - offset
                ? (size_t)check
                : sizeof(message) - offset - 1;

  if (is_errno && offset + 1 < sizeof(message)) {
    if ((check = snprintf(message + offset, sizeof(message) - offset, ": %s",
                          strerror(saved))) < 0)
      return;
    if (check > 0)
      offset += (size_t)check < sizeof(message) - offset
                    ? (size_t)check
                    : sizeof(message) - offset - 1;
  }

  if (offset + 1 < sizeof(message)) {
    message[offset++] = '\n';
  } else {
    memcpy(message + sizeof(message) - 5, "...\n", 4);
    offset = sizeof(message) - 1;
  }

  write_all(message, offset, is_error);
}

void log_error(const char *format, ...) {
  va_list argv;
  va_start(argv, format);
  log_message(format, argv, "error", false, true);
  va_end(argv);
}

void log_warn(const char *format, ...) {
  va_list argv;
  va_start(argv, format);
  log_message(format, argv, "warning", false, false);
  va_end(argv);
}

void log_info(const char *format, ...) {
  va_list argv;
  va_start(argv, format);
  log_message(format, argv, NULL, false, false);
  va_end(argv);
}

void log_errno(const char *format, ...) {
  va_list argv;
  va_start(argv, format);
  log_message(format, argv, "error", true, true);
  va_end(argv);
}
