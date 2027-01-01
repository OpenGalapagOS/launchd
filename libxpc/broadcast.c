// SPDX-License-Identifier: Apache-2.0
// Notifications to other programs (xpc/broadcast.h). distnoted/main.c is the other end.
#include "broadcast_messages.h"
#include "internal.h"
#include <Block.h>
#include <errno.h>
#include <os/lock.h>
#include <string.h>
#include <xpc/broadcast.h>
#include <xpc/connection.h>

static struct {
	dispatch_once_t once;
	xpc_connection_t service;
	xpc_broadcast_handler_t handler;
	os_unfair_lock lock; // of what follows
	xpc_object_t names;  // a dictionary, whose keys are what is watched
	bool all;
} known = {.lock = OS_UNFAIR_LOCK_INIT};

static xpc_object_t question_of(const char *what, const char *name)
{
	xpc_object_t question = xpc_dictionary_create_empty();

	xpc_dictionary_set_string(question, BROADCAST_ASK, what);
	if (name != NULL) {
		xpc_dictionary_set_string(question, BROADCAST_NAME, name);
	}
	return question;
}

static void send_alone(xpc_object_t question)
{
	xpc_connection_send_message(known.service, question);
	xpc_release(question);
}

// A new service knows nobody.
static void watch_again(void)
{
	os_unfair_lock_lock(&known.lock);
	if (known.all) {
		send_alone(question_of(BROADCAST_WATCH, NULL));
	}
	xpc_dictionary_apply(known.names, ^bool(const char *name, xpc_object_t value) {
		send_alone(question_of(BROADCAST_WATCH, name));
		return true;
	});
	os_unfair_lock_unlock(&known.lock);
}

static void prepare(void *nothing)
{
	known.names = xpc_dictionary_create_empty();
	known.service = xpc_connection_create_mach_service(BROADCAST_SERVICE, NULL, 0);
	xpc_connection_set_event_handler(known.service, ^(xpc_object_t event) {
		if (event == XPC_ERROR_CONNECTION_INTERRUPTED) {
			watch_again();
		} else if (xpc_is(event, XPC_TYPE_DICTIONARY) && known.handler != NULL) {
			const char *name = xpc_dictionary_get_string(event, BROADCAST_NAME);
			if (name != NULL) {
				known.handler(name, xpc_dictionary_get_string(event, BROADCAST_OBJECT),
				    xpc_dictionary_get_dictionary(event, BROADCAST_INFO),
				    xpc_dictionary_get_uint64(event, BROADCAST_FLAGS));
			}
		}
	});
	xpc_connection_activate(known.service);
}

// Takes the question.
static int ask(xpc_object_t question)
{
	xpc_object_t answer = xpc_connection_send_message_with_reply_sync(known.service, question);

	// The service ended before it answered. launchd begins it again.
	if (answer == XPC_ERROR_CONNECTION_INTERRUPTED) {
		answer = xpc_connection_send_message_with_reply_sync(known.service, question);
	}
	xpc_release(question);
	int error = xpc_is(answer, XPC_TYPE_DICTIONARY) ? (int)xpc_dictionary_get_int64(answer, BROADCAST_ERROR) : EPIPE;
	xpc_release(answer);
	return error;
}

void xpc_broadcast_set_handler(xpc_broadcast_handler_t handler)
{
	known.handler = Block_copy(handler);
}

int xpc_broadcast_watch(const char *name, bool watches)
{
	dispatch_once_f(&known.once, NULL, prepare);
	os_unfair_lock_lock(&known.lock);
	if (name == NULL) {
		known.all = watches;
	} else {
		xpc_dictionary_set_value(known.names, name, watches ? XPC_BOOL_TRUE : NULL);
	}
	os_unfair_lock_unlock(&known.lock);
	return ask(question_of(watches ? BROADCAST_WATCH : BROADCAST_LEAVE, name));
}

int xpc_broadcast_send(const char *name, const char *object, xpc_object_t info, uint64_t flags)
{
	xpc_object_t question = question_of(BROADCAST_SEND, name);

	dispatch_once_f(&known.once, NULL, prepare);
	if (object != NULL) {
		xpc_dictionary_set_string(question, BROADCAST_OBJECT, object);
	}
	xpc_dictionary_set_value(question, BROADCAST_INFO, info);
	xpc_dictionary_set_uint64(question, BROADCAST_FLAGS, flags);
	// With an answer, so that it is there even if this program ends now.
	return ask(question);
}
