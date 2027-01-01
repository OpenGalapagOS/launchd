// SPDX-License-Identifier: Apache-2.0
// The settings of programs, as a program has them (xpc/settings.h). cfprefsd/main.c is the other end.
//
// A program keeps what it read. The service posts a notification each time it writes a file, and to look whether there
// was one is a look at memory. What the program sets goes into what it keeps, and to the service in the background.
#include "internal.h"
#include "settings_messages.h"
#include <errno.h>
#include <notify.h>
#include <os/lock.h>
#include <stdlib.h>
#include <string.h>
#include <xpc/connection.h>
#include <xpc/settings.h>

struct xpc_settings_s {
	struct xpc_settings_s *next;
	char *file;
	int watch; // the token of the notification, or -1
	os_unfair_lock lock; // of what follows
	uint64_t version;
	xpc_object_t values;
	// What the service does not have yet: with it now, and for the next time. A key that is taken away has null.
	xpc_object_t sending, waiting;
	bool is_for_all, is_asked; // to send
	int error;
};

static struct {
	os_unfair_lock lock;
	struct xpc_settings_s *all;
	dispatch_once_t once;
	xpc_connection_t service;
	dispatch_queue_t sends;
} known = {.lock = OS_UNFAIR_LOCK_INIT};

static void prepare(void *nothing)
{
	known.sends = dispatch_queue_create("xpc.settings", DISPATCH_QUEUE_SERIAL);
	known.service = xpc_connection_create_mach_service(SETTINGS_SERVICE, NULL, 0);
	xpc_connection_set_event_handler(known.service, ^(xpc_object_t event) {});
	xpc_connection_activate(known.service);
}

// The answer, or NULL with the reason.
static xpc_object_t asked(xpc_object_t question, int *error)
{
	xpc_object_t answer = xpc_connection_send_message_with_reply_sync(known.service, question);

	// The service ended before it answered. launchd begins it again, and to ask for the same twice does no harm.
	for (int count = 0; count < 3 && answer == XPC_ERROR_CONNECTION_INTERRUPTED; count++) {
		answer = xpc_connection_send_message_with_reply_sync(known.service, question);
	}
	if (xpc_is(answer, XPC_TYPE_DICTIONARY)) {
		*error = (int)xpc_dictionary_get_int64(answer, SETTINGS_ERROR);
		return answer;
	}
	*error = EPIPE;
	xpc_release(answer);
	return NULL;
}

static xpc_object_t question_of(const char *what, const char *file)
{
	xpc_object_t question = xpc_dictionary_create_empty();

	xpc_dictionary_set_string(question, SETTINGS_ASK, what);
	xpc_dictionary_set_string(question, SETTINGS_FILE, file);
	return question;
}

static xpc_object_t read_from_service(const char *file, int *error)
{
	xpc_object_t question = question_of(SETTINGS_READ, file), answer = asked(question, error), values = NULL;

	xpc_release(question);
	if (answer != NULL) {
		values = xpc_dictionary_get_dictionary(answer, SETTINGS_VALUES);
		values = values != NULL ? xpc_retain(values) : xpc_dictionary_create_empty();
		xpc_release(answer);
	}
	return values;
}

static void apply(xpc_object_t values, xpc_object_t changes)
{
	if (changes == NULL) {
		return;
	}
	xpc_dictionary_apply(changes, ^bool(const char *key, xpc_object_t value) {
		xpc_dictionary_set_value(values, key, xpc_is(value, XPC_TYPE_NULL) ? NULL : value);
		return true;
	});
}

// Whether the service wrote the file since the last look. Without notifications nobody can say, and then it is not
// known before the next wait.
static bool was_written(xpc_settings_t it)
{
	int was = 0;

	return it->watch != -1 && notify_check(it->watch, &was) == NOTIFY_STATUS_OK && was;
}

// Takes what the service has now. Another thread may set something meanwhile, which then counts.
static void read_again(xpc_settings_t it)
{
	int error;
	xpc_object_t values = read_from_service(it->file, &error);

	if (values == NULL) {
		return; // The service is away for now, and what is here is the best there is.
	}
	os_unfair_lock_lock(&it->lock);
	apply(values, it->sending);
	apply(values, it->waiting);
	xpc_object_t old = it->values;
	it->values = values;
	it->version++;
	os_unfair_lock_unlock(&it->lock);
	xpc_release(old);
}

static void look(xpc_settings_t it)
{
	if (was_written(it)) {
		read_again(it);
	}
}

xpc_settings_t xpc_settings_open(const char *file)
{
	dispatch_once_f(&known.once, NULL, prepare);
	os_unfair_lock_lock(&known.lock);
	struct xpc_settings_s *it = known.all;
	while (it != NULL && strcmp(it->file, file) != 0) {
		it = it->next;
	}
	os_unfair_lock_unlock(&known.lock);
	if (it != NULL) {
		return it;
	}

	char name[sizeof(SETTINGS_WRITTEN) + strlen(file)];
	int error, watch = -1, was;
	strcpy(stpcpy(name, SETTINGS_WRITTEN), file);
	// To watch comes before to read, so that nothing is missed between both.
	if (notify_register_check(name, &watch) == NOTIFY_STATUS_OK) {
		notify_check(watch, &was);
	} else {
		watch = -1;
	}
	xpc_object_t values = read_from_service(file, &error);
	if (values == NULL) {
		if (watch != -1) {
			notify_cancel(watch);
		}
		return NULL;
	}
	it = calloc(1, sizeof(*it));
	char *kept = strdup(file);
	if (it == NULL || kept == NULL) {
		xpc_misused("no memory for settings");
	}
	*it = (struct xpc_settings_s){.file = kept, .watch = watch, .lock = OS_UNFAIR_LOCK_INIT, .values = values,
	    .version = 1};
	// Another thread may have been as fast. Then there are two, and both are right.
	os_unfair_lock_lock(&known.lock);
	it->next = known.all;
	known.all = it;
	os_unfair_lock_unlock(&known.lock);
	return it;
}

xpc_object_t xpc_settings_copy_value(xpc_settings_t it, const char *key)
{
	look(it);
	os_unfair_lock_lock(&it->lock);
	xpc_object_t value = xpc_dictionary_get_value(it->values, key);
	if (value != NULL) {
		xpc_retain(value);
	}
	os_unfair_lock_unlock(&it->lock);
	return value;
}

xpc_object_t xpc_settings_copy_all(xpc_settings_t it)
{
	xpc_object_t all = xpc_dictionary_create_empty();

	look(it);
	os_unfair_lock_lock(&it->lock);
	apply(all, it->values);
	os_unfair_lock_unlock(&it->lock);
	return all;
}

uint64_t xpc_settings_get_version(xpc_settings_t it)
{
	look(it);
	os_unfair_lock_lock(&it->lock);
	uint64_t version = it->version;
	os_unfair_lock_unlock(&it->lock);
	return version;
}

// On `sends`.
static void send_waiting(xpc_settings_t it)
{
	os_unfair_lock_lock(&it->lock);
	xpc_object_t changes = it->sending = it->waiting;
	bool is_for_all = it->is_for_all;
	it->waiting = NULL;
	it->is_asked = false;
	os_unfair_lock_unlock(&it->lock);
	if (changes == NULL) {
		return;
	}
	int error;
	xpc_object_t question = question_of(SETTINGS_WRITE, it->file);
	xpc_dictionary_set_value(question, SETTINGS_VALUES, changes);
	xpc_dictionary_set_bool(question, SETTINGS_FOR_ALL, is_for_all);
	xpc_object_t answer = asked(question, &error);
	xpc_release(question);
	if (answer != NULL) {
		xpc_release(answer);
	}
	os_unfair_lock_lock(&it->lock);
	it->sending = NULL;
	it->error = it->error ? it->error : error;
	os_unfair_lock_unlock(&it->lock);
	xpc_release(changes);
}

void xpc_settings_set_value(xpc_settings_t it, const char *key, xpc_object_t value)
{
	// What was set is a copy, since the caller's may change.
	xpc_object_t its = value != NULL ? xpc_copy(value) : xpc_null_create();

	look(it);
	os_unfair_lock_lock(&it->lock);
	if (it->waiting == NULL) {
		it->waiting = xpc_dictionary_create_empty();
	}
	xpc_dictionary_set_value(it->waiting, key, its);
	xpc_dictionary_set_value(it->values, key, value != NULL ? its : NULL);
	it->version++;
	bool is_first = !it->is_asked;
	it->is_asked = true;
	os_unfair_lock_unlock(&it->lock);
	xpc_release(its);
	if (is_first) {
		dispatch_async(known.sends, ^{ send_waiting(it); });
	}
}

void xpc_settings_set_readable_by_all(xpc_settings_t it, bool readable)
{
	os_unfair_lock_lock(&it->lock);
	it->is_for_all = readable;
	os_unfair_lock_unlock(&it->lock);
}

int xpc_settings_wait(xpc_settings_t it)
{
	dispatch_sync(known.sends, ^{ send_waiting(it); });
	if (it->watch == -1) {
		read_again(it);
	}
	os_unfair_lock_lock(&it->lock);
	int error = it->error;
	it->error = 0;
	os_unfair_lock_unlock(&it->lock);
	return error;
}
