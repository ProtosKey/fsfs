#ifndef LOGGER_H
#define LOGGER_H

void log_error(const char *format, ...);
void log_warn(const char *format, ...);
void log_info(const char *format, ...);
void log_errno(const char *format, ...);

#endif
