// SPDX-License-Identifier: Apache-2.0
// The first process. It starts the services that the folders below describe, and everything else is started by them
// or by what somebody asks of launchd.
#include "process.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <servers/bootstrap.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

// There is one user, so that what starts with the system and what starts with the user are the same.
static const char *const folders[] = {
    "/System/Library/LaunchDaemons",
    "/Library/LaunchDaemons",
    "/System/Library/LaunchAgents",
    "/Library/LaunchAgents",
};

// Why a file is not to be trusted: whoever can write it can start anything as launchd's user.
static const char *doubt(const struct stat *file)
{
	if (!S_ISREG(file->st_mode)) {
		return "it is no file";
	}
	if (file->st_uid != 0 && file->st_uid != geteuid()) {
		return "it is somebody else's";
	}
	return file->st_mode & (S_IWGRP | S_IWOTH) ? "others may write it" : NULL;
}

static void load_file(int folder, const char *path, const char *name)
{
	int file = openat(folder, name, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	struct stat what;
	const char *why = "it cannot be read";

	if (file >= 0 && fstat(file, &what) == 0 && (why = doubt(&what)) == NULL) {
		char *bytes = malloc((size_t)what.st_size + 1);
		ssize_t length = bytes != NULL ? read(file, bytes, (size_t)what.st_size) : -1;
		xpc_object_t description = length > 0 ? xpc_create_from_plist(bytes, (size_t)length) : NULL;
		why = description != NULL ? system_load(description) : "it is no property list";
		if (description != NULL) {
			xpc_release(description);
		}
		free(bytes);
	}
	if (file >= 0) {
		close(file);
	}
	if (why != NULL) {
		fprintf(stderr, "launchd: %s/%s: %s\n", path, name, why);
	}
}

static int is_list(const struct dirent *entry)
{
	size_t length = strlen(entry->d_name);

	return entry->d_name[0] != '.' && length > 6 && !strcmp(entry->d_name + length - 6, ".plist");
}

static void load_folder(const char *path)
{
	struct dirent **entries;
	int folder = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	int count = folder >= 0 ? scandir(path, &entries, is_list, alphasort) : -1;

	for (int at = 0; at < count; at++) {
		load_file(folder, path, entries[at]->d_name);
		free(entries[at]);
	}
	if (count >= 0) {
		free(entries);
	}
	if (folder >= 0) {
		close(folder);
	}
}

static void on_signal(int number, dispatch_block_t handler)
{
	signal(number, SIG_IGN);
	dispatch_source_t source =
	    dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, (uintptr_t)number, 0, dispatch_get_main_queue());
	dispatch_source_set_event_handler(source, handler);
	dispatch_activate(source);
}

// The processes that are over: services, and as the first process all whose parents are gone.
static void collect(void)
{
	int status;
	pid_t process;

	while ((process = waitpid(-1, &status, WNOHANG)) > 0 || (process < 0 && errno == EINTR)) {
		if (process > 0) {
			system_ended(process, status);
		}
	}
}

int main(void)
{
	static const struct processes real = {process_start, process_signal};
	mach_port_options_t options = {.flags = MPO_INSERT_SEND_RIGHT | MPO_QLIMIT, .mpl.mpl_qlimit = 64};
	mach_port_t port;

	// The first process may have no open files, and the next that it opens must not become one of these.
	for (int file = open("/dev/null", O_RDWR); file >= 0; file = dup(file)) {
		if (file > STDERR_FILENO) {
			close(file);
			break;
		}
	}
	if (mach_port_construct(mach_task_self(), &options, 0, &port) != KERN_SUCCESS) {
		fprintf(stderr, "launchd: there is no port\n");
		return EXIT_FAILURE;
	}
	// launchd must never ask itself for a service, and wait.
	bootstrap_port = MACH_PORT_NULL;
	system_begin(&real, dispatch_get_main_queue(), port);
	// SIG_IGN would make the kernel collect them itself.
	on_signal(SIGCHLD, ^{ collect(); });
	signal(SIGCHLD, SIG_DFL);
	on_signal(SIGTERM, ^{ system_end(^{ exit(EXIT_SUCCESS); }); });
	on_signal(SIGHUP, ^{});
	signal(SIGPIPE, SIG_IGN);
	dispatch_async(dispatch_get_main_queue(), ^{
		for (size_t at = 0; at < sizeof(folders) / sizeof(folders[0]); at++) {
			load_folder(folders[at]);
		}
	});
	dispatch_main();
}
