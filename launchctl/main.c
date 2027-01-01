// SPDX-License-Identifier: Apache-2.0
// Asks launchd to do something, from the command line. The commands are those of the manual page launchctl(1) that
// make sense where there is one domain: load and unload, start and stop, list, and their newer names.
#include <errno.h>
#include <fcntl.h>
#include <servers/bootstrap.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sysexits.h>
#include <unistd.h>
#include <xpc/private.h>

// Sends it, and gives the answer, or NULL with a word about why.
static xpc_object_t asked(xpc_object_t question)
{
	xpc_object_t answer = NULL;
	kern_return_t result = bootstrap_port != MACH_PORT_NULL ? xpc_port_ask(bootstrap_port, question, &answer)
	                                                         : MACH_SEND_INVALID_DEST;

	if (result != KERN_SUCCESS) {
		fprintf(stderr, "launchctl: launchd does not answer (%#x)\n", result);
		return NULL;
	}
	return answer;
}

static int did(xpc_object_t question, const char *about)
{
	xpc_object_t answer = asked(question);
	int error = answer != NULL ? (int)xpc_dictionary_get_int64(answer, "error") : EIO;

	if (answer != NULL && error != 0) {
		const char *why = xpc_dictionary_get_string(answer, "why");
		fprintf(stderr, "launchctl: %s: %s\n", about, why != NULL ? why : strerror(error));
	}
	if (answer != NULL) {
		xpc_release(answer);
	}
	return error != 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}

static xpc_object_t question(const char *ask)
{
	xpc_object_t made = xpc_dictionary_create_empty();

	xpc_dictionary_set_string(made, "ask", ask);
	return made;
}

static xpc_object_t description_at(const char *path)
{
	int file = open(path, O_RDONLY | O_CLOEXEC);
	struct stat what;
	xpc_object_t made = NULL;

	if (file < 0 || fstat(file, &what) != 0) {
		fprintf(stderr, "launchctl: %s: %s\n", path, strerror(errno));
	} else {
		char *bytes = malloc((size_t)what.st_size + 1);
		ssize_t length = bytes != NULL ? read(file, bytes, (size_t)what.st_size) : -1;
		made = length > 0 ? xpc_create_from_plist(bytes, (size_t)length) : NULL;
		free(bytes);
		if (made == NULL) {
			fprintf(stderr, "launchctl: %s: it is no property list\n", path);
		}
	}
	if (file >= 0) {
		close(file);
	}
	return made;
}

static int load(const char *path)
{
	xpc_object_t description = description_at(path);

	if (description == NULL) {
		return EXIT_FAILURE;
	}
	xpc_object_t its = question("load");
	xpc_dictionary_set_value(its, "description", description);
	int result = did(its, path);
	xpc_release(its);
	xpc_release(description);
	return result;
}

static int with_label(const char *ask, const char *label)
{
	xpc_object_t its = question(ask);

	// A name like system/org.example has the domain first, and there is one.
	const char *last = strrchr(label, '/');
	xpc_dictionary_set_string(its, "label", last != NULL ? last + 1 : label);
	int result = did(its, label);
	xpc_release(its);
	return result;
}

static int unload(const char *path)
{
	xpc_object_t description = description_at(path);
	const char *label = description != NULL ? xpc_dictionary_get_string(description, "Label") : NULL;
	int result = EXIT_FAILURE;

	if (label != NULL) {
		result = with_label("remove", label);
	} else if (description != NULL) {
		fprintf(stderr, "launchctl: %s: there is no Label\n", path);
	}
	if (description != NULL) {
		xpc_release(description);
	}
	return result;
}

static int list(const char *label)
{
	xpc_object_t its = question("list"), answer = asked(its);
	xpc_object_t all = answer != NULL ? xpc_dictionary_get_array(answer, "services") : NULL;
	int result = label != NULL || all == NULL ? EXIT_FAILURE : EXIT_SUCCESS;

	if (all != NULL && label == NULL) {
		printf("PID\tStatus\tLabel\n");
	}
	for (size_t at = 0; all != NULL && at < xpc_array_get_count(all); at++) {
		xpc_object_t one = xpc_array_get_dictionary(all, at);
		const char *name = xpc_dictionary_get_string(one, "label");
		int64_t process = xpc_dictionary_get_int64(one, "pid");
		int status = (int)xpc_dictionary_get_int64(one, "status");
		status = WIFSIGNALED(status) ? -WTERMSIG(status) : WEXITSTATUS(status);
		if (label != NULL && strcmp(label, name) != 0) {
			continue;
		}
		if (process != 0) {
			printf("%lld\t%d\t%s\n", process, status, name);
		} else {
			printf("-\t%d\t%s\n", status, name);
		}
		result = EXIT_SUCCESS;
	}
	if (answer != NULL) {
		xpc_release(answer);
	}
	xpc_release(its);
	return result;
}

static int usage(void)
{
	fprintf(stderr, "launchctl load|bootstrap [domain] file...   begins with the services of these descriptions\n"
	                "launchctl unload file...                    ends them, and forgets them\n"
	                "launchctl remove|bootout label              the same, by its label\n"
	                "launchctl start|kickstart label             starts one now\n"
	                "launchctl stop label                        ends one until it is wanted again\n"
	                "launchctl list [label]                      what there is, and what runs\n");
	return EX_USAGE;
}

int main(int count, char *arguments[])
{
	const char *command = count > 1 ? arguments[1] : "";
	int first = 2, result = EXIT_SUCCESS;

	if (!strcmp(command, "list") && count <= 3) {
		return list(count == 3 ? arguments[2] : NULL);
	}
	// Flags like -w and -k change nothing here, and a domain is the only one.
	while (first < count && arguments[first][0] == '-') {
		first++;
	}
	if (!strcmp(command, "bootstrap") && first + 1 < count) {
		first++;
	}
	if (first >= count) {
		return usage();
	}
	for (int at = first; at < count; at++) {
		const char *what = arguments[at];
		if (!strcmp(command, "load") || !strcmp(command, "bootstrap")) {
			result |= load(what);
		} else if (!strcmp(command, "unload")) {
			result |= unload(what);
		} else if (!strcmp(command, "remove") || !strcmp(command, "bootout")) {
			result |= with_label("remove", what);
		} else if (!strcmp(command, "start") || !strcmp(command, "kickstart")) {
			result |= with_label("start", what);
		} else if (!strcmp(command, "stop")) {
			result |= with_label("stop", what);
		} else {
			return usage();
		}
	}
	return result;
}
