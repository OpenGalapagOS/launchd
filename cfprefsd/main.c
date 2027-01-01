// SPDX-License-Identifier: Apache-2.0
// The service that keeps the settings of programs. libxpc/settings.c asks it, and settings_messages.h says how.
//
// It works as root, and a program may ask for any file. So each question is done as the user who asks: the kernel then
// decides what that user may read and write, as if the program did it itself.
#include "../libxpc/settings_messages.h"
#include "files.h"
#include <bsm/libbsm.h>
#include <errno.h>
#include <notify.h>
#include <pthread.h>
#include <pthread/private.h>
#include <string.h>
#include <sys/kauth.h>
#include <unistd.h>
#include <xpc/connection.h>

static int work_as(uid_t user, gid_t group)
{
	if (user == geteuid()) {
		return 0;
	}
	return pthread_setugid_np(user, group) == 0 ? 0 : errno;
}

static void work_as_oneself(void)
{
	pthread_setugid_np(KAUTH_UID_NONE, KAUTH_GID_NONE);
}

static void post(const char *file)
{
	char name[sizeof(SETTINGS_WRITTEN) + strlen(file)];

	strcpy(stpcpy(name, SETTINGS_WRITTEN), file);
	notify_post(name);
}

static int answer_question(xpc_object_t question, xpc_object_t answer)
{
	const char *what = xpc_dictionary_get_string(question, SETTINGS_ASK);
	const char *file = xpc_dictionary_get_string(question, SETTINGS_FILE);
	xpc_object_t changes = xpc_dictionary_get_dictionary(question, SETTINGS_VALUES);
	size_t length = file != NULL ? strlen(file) : 0;

	if (what == NULL || length < 8 || length > 1000 || file[0] != '/' || file[length - 7] == '/' ||
	    strcmp(file + length - 6, ".plist") != 0) {
		return EINVAL;
	}
	bool writes = !strcmp(what, SETTINGS_WRITE);
	if (writes ? changes == NULL : strcmp(what, SETTINGS_READ) != 0) {
		return EINVAL;
	}
	audit_token_t who;
	xpc_dictionary_get_audit_token(question, &who);
	int error = work_as(audit_token_to_euid(who), audit_token_to_egid(who));
	if (error != 0) {
		return error;
	}
	if (writes) {
		error = settings_change(file, changes, xpc_dictionary_get_bool(question, SETTINGS_FOR_ALL));
	} else {
		xpc_object_t values = settings_read(file, &error);
		if (values != NULL) {
			xpc_dictionary_set_value(answer, SETTINGS_VALUES, values);
			xpc_release(values);
		}
	}
	work_as_oneself();
	if (writes && error == 0) {
		post(file);
	}
	return error;
}

static void serve(xpc_connection_t from)
{
	xpc_connection_set_event_handler(from, ^(xpc_object_t question) {
		if (xpc_get_type(question) != XPC_TYPE_DICTIONARY) {
			return;
		}
		xpc_object_t answer = xpc_dictionary_create_reply(question);
		if (answer == NULL) {
			return; // It asks for nothing.
		}
		xpc_dictionary_set_int64(answer, SETTINGS_ERROR, answer_question(question, answer));
		xpc_connection_send_message(from, answer);
		xpc_release(answer);
	});
	xpc_connection_activate(from);
}

int main(void)
{
	// One after another, so that two changes of a file do not meet.
	dispatch_queue_t queue = dispatch_queue_create("settings", DISPATCH_QUEUE_SERIAL);
	xpc_connection_t listener = xpc_connection_create_mach_service(SETTINGS_SERVICE, queue,
	    XPC_CONNECTION_MACH_SERVICE_LISTENER);

	xpc_connection_set_event_handler(listener, ^(xpc_object_t from) {
		if (xpc_get_type(from) == XPC_TYPE_CONNECTION) {
			xpc_connection_set_target_queue((xpc_connection_t)from, queue);
			serve((xpc_connection_t)from);
		} else {
			_exit(1); // The name is another's, and launchd may try again.
		}
	});
	xpc_connection_activate(listener);
	dispatch_main();
}
