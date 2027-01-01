// SPDX-License-Identifier: Apache-2.0
// The service that passes notifications on between the programs of a user. libxpc/broadcast.c asks it, and
// broadcast_messages.h says how.
#include "../libxpc/broadcast_messages.h"
#include <bsm/libbsm.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xpc/private.h>

// A program that watches.
struct listener {
	struct listener *next;
	xpc_connection_t connection;
	uid_t user;
	xpc_object_t names; // a dictionary, whose keys are what it watches
	bool all;
};

static struct listener *listeners;

static struct listener **find(xpc_connection_t connection)
{
	struct listener **at = &listeners;

	while (*at != NULL && (*at)->connection != connection) {
		at = &(*at)->next;
	}
	return at;
}

static void watch(xpc_connection_t from, uid_t user, const char *name, bool watches)
{
	struct listener *it = *find(from);

	if (it == NULL) {
		if (!watches) {
			return;
		}
		it = calloc(1, sizeof(*it));
		if (it == NULL) {
			abort(); // launchd begins the service again.
		}
		*it = (struct listener){listeners, from, user, xpc_dictionary_create_empty(), false};
		listeners = it;
	}
	if (name == NULL) {
		it->all = watches;
	} else if (watches) {
		xpc_dictionary_set_bool(it->names, name, true);
	} else {
		xpc_dictionary_set_value(it->names, name, NULL);
	}
}

static void forget(xpc_connection_t from)
{
	struct listener **at = find(from), *it = *at;

	if (it != NULL) {
		*at = it->next;
		xpc_release(it->names);
		free(it);
	}
}

static void pass_on(xpc_object_t question, const char *name, uid_t user)
{
	static const char *const parts[] = {BROADCAST_NAME, BROADCAST_OBJECT, BROADCAST_INFO, BROADCAST_FLAGS};
	xpc_object_t message = xpc_dictionary_create_empty();

	for (size_t at = 0; at < sizeof(parts) / sizeof(parts[0]); at++) {
		xpc_dictionary_set_value(message, parts[at], xpc_dictionary_get_value(question, parts[at]));
	}
	for (struct listener *it = listeners; it != NULL; it = it->next) {
		if (it->user == user && (it->all || xpc_dictionary_get_value(it->names, name) != NULL)) {
			xpc_connection_send_message(it->connection, message);
		}
	}
	xpc_release(message);
}

static int answer_question(xpc_connection_t from, xpc_object_t question)
{
	const char *what = xpc_dictionary_get_string(question, BROADCAST_ASK);
	const char *name = xpc_dictionary_get_string(question, BROADCAST_NAME);
	audit_token_t who;

	xpc_dictionary_get_audit_token(question, &who);
	uid_t user = audit_token_to_euid(who);
	if (what == NULL) {
		return EINVAL;
	}
	if (!strcmp(what, BROADCAST_WATCH) || !strcmp(what, BROADCAST_LEAVE)) {
		watch(from, user, name, !strcmp(what, BROADCAST_WATCH));
		return 0;
	}
	if (strcmp(what, BROADCAST_SEND) != 0 || name == NULL) {
		return EINVAL;
	}
	pass_on(question, name, user);
	return 0;
}

static void serve(xpc_connection_t from)
{
	xpc_connection_set_event_handler(from, ^(xpc_object_t question) {
		if (xpc_get_type(question) != XPC_TYPE_DICTIONARY) {
			forget(from);
			return;
		}
		int error = answer_question(from, question);
		xpc_object_t answer = xpc_dictionary_create_reply(question);
		if (answer != NULL) {
			xpc_dictionary_set_int64(answer, BROADCAST_ERROR, error);
			xpc_connection_send_message(from, answer);
			xpc_release(answer);
		}
	});
	xpc_connection_activate(from);
}

int main(void)
{
	// One after another, so that all see what was sent in the same order.
	dispatch_queue_t queue = dispatch_queue_create("broadcasts", DISPATCH_QUEUE_SERIAL);
	xpc_connection_t listener = xpc_connection_create_mach_service(BROADCAST_SERVICE, queue,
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
