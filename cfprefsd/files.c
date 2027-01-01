// SPDX-License-Identifier: Apache-2.0
// Settings in property lists. Every function works as the user that the thread is at the time.
#include "files.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LARGEST (64 << 20)

static xpc_object_t read_open(int opened, int *error)
{
	struct stat its;

	if (fstat(opened, &its) != 0) {
		*error = errno;
		return NULL;
	}
	if (!S_ISREG(its.st_mode) || its.st_size > LARGEST) {
		*error = EFTYPE;
		return NULL;
	}
	size_t length = (size_t)its.st_size, got = 0;
	char *bytes = malloc(length + 1);
	while (bytes != NULL && got < length) {
		ssize_t more = read(opened, bytes + got, length - got);
		if (more <= 0) {
			*error = more < 0 ? errno : EFTYPE;
			free(bytes);
			return NULL;
		}
		got += (size_t)more;
	}
	xpc_object_t values = bytes != NULL ? xpc_create_from_plist(bytes, length) : NULL;
	free(bytes);
	if (values != NULL && xpc_get_type(values) != XPC_TYPE_DICTIONARY) {
		xpc_release(values);
		values = NULL;
	}
	*error = values == NULL ? EFTYPE : 0;
	return values;
}

xpc_object_t settings_read(const char *file, int *error)
{
	// One that somebody has to write into first would hold up everybody.
	int opened = open(file, O_RDONLY | O_CLOEXEC | O_NONBLOCK);

	if (opened < 0) {
		*error = errno == ENOENT ? 0 : errno;
		return errno == ENOENT ? xpc_dictionary_create_empty() : NULL;
	}
	xpc_object_t values = read_open(opened, error);
	close(opened);
	return values;
}

// Makes the folders down to the one that the file is in.
static void make_folders(const char *file)
{
	char path[strlen(file) + 1];

	strcpy(path, file);
	for (char *at = strchr(path + 1, '/'); at != NULL; at = strchr(at + 1, '/')) {
		*at = '\0';
		mkdir(path, 0700); // One that is there stays as it is.
		*at = '/';
	}
}

static int write_all(int opened, const char *bytes, size_t length)
{
	while (length > 0) {
		ssize_t written = write(opened, bytes, length);
		if (written < 0) {
			return errno;
		}
		bytes += written;
		length -= (size_t)written;
	}
	return fsync(opened) == 0 ? 0 : errno;
}

static int replace(const char *file, const void *bytes, size_t length, mode_t mode)
{
	char beside[strlen(file) + sizeof(".XXXXXXXX")];

	strcpy(stpcpy(beside, file), ".XXXXXXXX");
	int opened = mkostemp(beside, O_CLOEXEC);
	if (opened < 0 && errno == ENOENT) {
		make_folders(file);
		strcpy(stpcpy(beside, file), ".XXXXXXXX");
		opened = mkostemp(beside, O_CLOEXEC);
	}
	if (opened < 0) {
		return errno;
	}
	int error = write_all(opened, bytes, length);
	if (error == 0 && fchmod(opened, mode) != 0) {
		error = errno;
	}
	close(opened);
	if (error == 0 && rename(beside, file) != 0) {
		error = errno;
	}
	if (error != 0) {
		unlink(beside);
	}
	return error;
}

// One that cannot be read is put aside before it is written anew, since somebody may still get something out of it.
static int put_aside(const char *file)
{
	char aside[strlen(file) + sizeof(".damaged")];

	strcpy(stpcpy(aside, file), ".damaged");
	return rename(file, aside) == 0 ? 0 : errno;
}

int settings_change(const char *file, xpc_object_t changes, bool is_for_all)
{
	int error = 0;
	struct stat its;
	xpc_object_t values = settings_read(file, &error);

	if (error == EFTYPE && (error = put_aside(file)) == 0) {
		values = xpc_dictionary_create_empty();
	}
	if (values == NULL) {
		return error;
	}
	xpc_dictionary_apply(changes, ^bool(const char *key, xpc_object_t value) {
		xpc_dictionary_set_value(values, key, xpc_get_type(value) == XPC_TYPE_NULL ? NULL : value);
		return true;
	});
	if (xpc_dictionary_get_count(values) == 0) {
		xpc_release(values);
		return unlink(file) == 0 || errno == ENOENT ? 0 : errno;
	}
	size_t length = 0;
	void *bytes = xpc_create_plist(values, &length);
	xpc_release(values);
	// What could not be read again is not written. It would take all other settings with it.
	xpc_object_t again = bytes != NULL && length <= LARGEST ? xpc_create_from_plist(bytes, length) : NULL;
	if (again == NULL) {
		free(bytes);
		return EINVAL;
	}
	xpc_release(again);
	mode_t mode = is_for_all ? 0644 : stat(file, &its) == 0 ? its.st_mode & 0777 : 0600;
	error = replace(file, bytes, length, mode);
	free(bytes);
	return error;
}
