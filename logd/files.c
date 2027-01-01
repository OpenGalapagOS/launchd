// SPDX-License-Identifier: Apache-2.0
#include "files.h"
#include "../libxpc/log_messages.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// A text from somebody else. What could move the cursor of who reads it, or look like a line of its own, is written
// as its number.
static void put(FILE *to, const char *text, bool is_name)
{
	for (; *text != 0; text++) {
		unsigned char one = (unsigned char)*text;
		if (one == '\n' && !is_name) {
			if (text[1] != 0) {
				fputs("\n\t", to);
			}
		} else if ((one < ' ' && (one != '\t' || is_name)) || one == 0x7f) {
			fprintf(to, "\\%03o", one);
		} else {
			putc(one, to);
		}
	}
}

static const char *level_of(uint64_t level)
{
	switch (level) {
	case 0x01: return "Info";
	case 0x02: return "Debug";
	case 0x10: return "Error";
	case 0x11: return "Fault";
	default: return "Default";
	}
}

char *log_line(xpc_object_t message, pid_t sender, size_t *length)
{
	const char *text = xpc_dictionary_get_string(message, LOG_TEXT);
	const char *program = xpc_dictionary_get_string(message, LOG_PROGRAM);
	const char *library = xpc_dictionary_get_string(message, LOG_LIBRARY);
	const char *subsystem = xpc_dictionary_get_string(message, LOG_SUBSYSTEM);
	const char *category = xpc_dictionary_get_string(message, LOG_CATEGORY);
	uint64_t when = xpc_dictionary_get_uint64(message, LOG_TIME);
	uint64_t lost = xpc_dictionary_get_uint64(message, LOG_LOST);
	time_t seconds = (time_t)(when / NSEC_PER_SEC);
	struct tm parts = {};
	char day[32], zone[16], *line = NULL;
	FILE *to = text != NULL ? open_memstream(&line, length) : NULL;

	if (to == NULL) {
		return NULL;
	}
	localtime_r(&seconds, &parts);
	strftime(day, sizeof(day), "%Y-%m-%d %H:%M:%S", &parts);
	strftime(zone, sizeof(zone), "%z", &parts);
	fprintf(to, "%s.%06u%s %-7s ", day, (unsigned)(when % NSEC_PER_SEC / 1000), zone,
	    level_of(xpc_dictionary_get_uint64(message, LOG_LEVEL)));
	put(to, program != NULL ? program : "?", true);
	fprintf(to, "[%d:%llu]", sender, xpc_dictionary_get_uint64(message, LOG_THREAD));
	if (library != NULL) {
		fputs(" (", to);
		put(to, library, true);
		putc(')', to);
	}
	if (subsystem != NULL) {
		fputs(" [", to);
		put(to, subsystem, true);
		putc(':', to);
		put(to, category != NULL ? category : "", true);
		putc(']', to);
	}
	if (lost != 0) {
		fprintf(to, " (%llu before this were lost)", lost);
	}
	putc(' ', to);
	put(to, text, false);
	putc('\n', to);
	if (fclose(to) != 0) {
		free(line);
		return NULL;
	}
	return line;
}

static void begin_next_file(void)
{
	char older[sizeof(LOG_FILE) + 8], newer[sizeof(LOG_FILE) + 8];

	for (int at = LOG_FILES - 1; at > 0; at--) {
		snprintf(older, sizeof(older), "%s.%d", LOG_FILE, at);
		snprintf(newer, sizeof(newer), at > 1 ? "%s.%d" : "%s", LOG_FILE, at - 1);
		rename(newer, older);
	}
}

int log_write(const char *lines, size_t length)
{
	struct stat its;

	// It is opened each time, so that a file that somebody moved away or removed is not written any more.
	if (stat(LOG_FILE, &its) == 0 && its.st_size > 0 && (size_t)its.st_size + length > LOG_MOST) {
		begin_next_file();
	}
	int file = open(LOG_FILE, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0640);
	if (file == -1) {
		return errno;
	}
	while (length != 0) {
		ssize_t count = write(file, lines, length);
		if (count == -1 && errno != EINTR) {
			int error = errno;
			close(file);
			return error;
		}
		count = count == -1 ? 0 : count;
		lines += count;
		length -= (size_t)count;
	}
	return close(file) == 0 ? 0 : errno;
}
