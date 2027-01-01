/* SPDX-License-Identifier: Apache-2.0 */
/* The log as lines in files. */
#pragma once
#include <stddef.h>
#include <sys/types.h>
#include <xpc/xpc.h>

/* The file of now. Those before it have .1, .2 and so on behind the name, and the last one is removed. */
#define LOG_FILE "/private/var/log/system.log"
#define LOG_FILES 5
#ifndef LOG_MOST
#define LOG_MOST (8 << 20) /* bytes in a file, before the next one begins */
#endif

/* The line of a message, which the caller frees. A text of several lines stays one message: each line but the first
 * begins with a tab. NULL for a message without a text. */
char *log_line(xpc_object_t message, pid_t sender, size_t *length);
/* An error of errno.h. */
int log_write(const char *lines, size_t length);
