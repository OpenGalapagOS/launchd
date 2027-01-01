// SPDX-License-Identifier: Apache-2.0
// What was copied, as a program sees it (xpc/pasteboard.h). pboard/main.c is the other end.
//
// The service has everything but the promises: the blocks that keep them are here, one pair for each generation that
// this program began.
#include "internal.h"
#include "pasteboard_messages.h"
#include <Block.h>
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <xpc/connection.h>
#include <xpc/pasteboard.h>

struct generation {
	struct generation *next;
	char *name;
	uint64_t count;
	xpc_pasteboard_provide_t provide;
	xpc_pasteboard_ended_t ended;
};

static struct {
	dispatch_once_t once;
	xpc_connection_t service;
	// A mutex, since a generation begins with a question: the service may say that it is over before this program
	// has the answer.
	pthread_mutex_t lock;
	struct generation *all;
} known = {.lock = PTHREAD_MUTEX_INITIALIZER};

static void forget(struct generation *it)
{
	if (it->ended != NULL) {
		it->ended(it->count);
		Block_release(it->ended);
	}
	if (it->provide != NULL) {
		Block_release(it->provide);
	}
	free(it->name);
	free(it);
}

static void end(const char *name, uint64_t count)
{
	pthread_mutex_lock(&known.lock);
	struct generation **at = &known.all;
	while (*at != NULL && ((*at)->count != count || strcmp((*at)->name, name) != 0)) {
		at = &(*at)->next;
	}
	struct generation *it = *at;
	if (it != NULL) {
		*at = it->next;
	}
	pthread_mutex_unlock(&known.lock);
	if (it != NULL) {
		forget(it);
	}
}

static void provide(const char *name, uint64_t count, uint64_t item, const char *type)
{
	xpc_pasteboard_provide_t its = NULL;

	pthread_mutex_lock(&known.lock);
	for (struct generation *it = known.all; it != NULL; it = it->next) {
		if (it->count == count && it->provide != NULL && strcmp(it->name, name) == 0) {
			its = Block_copy(it->provide);
			break;
		}
	}
	pthread_mutex_unlock(&known.lock);
	if (its != NULL) {
		its(count, item, type);
		Block_release(its);
	}
}

static void heard(xpc_object_t event)
{
	if (event == XPC_ERROR_CONNECTION_INTERRUPTED) {
		// The service ended, and with it all that was copied.
		pthread_mutex_lock(&known.lock);
		struct generation *all = known.all, *next;
		known.all = NULL;
		pthread_mutex_unlock(&known.lock);
		for (; all != NULL; all = next) {
			next = all->next;
			forget(all);
		}
		return;
	}
	if (!xpc_is(event, XPC_TYPE_DICTIONARY)) {
		return;
	}
	const char *says = xpc_dictionary_get_string(event, PASTEBOARD_SAY);
	const char *name = xpc_dictionary_get_string(event, PASTEBOARD_NAME);
	const char *type = xpc_dictionary_get_string(event, PASTEBOARD_TYPE);
	uint64_t count = xpc_dictionary_get_uint64(event, PASTEBOARD_COUNT);
	if (says == NULL || name == NULL) {
		return;
	}
	if (!strcmp(says, PASTEBOARD_ENDED)) {
		end(name, count);
	} else if (!strcmp(says, PASTEBOARD_PROVIDE) && type != NULL) {
		provide(name, count, xpc_dictionary_get_uint64(event, PASTEBOARD_ITEM), type);
		xpc_object_t answer = xpc_dictionary_create_reply(event);
		if (answer != NULL) {
			xpc_connection_send_message(known.service, answer);
			xpc_release(answer);
		}
	}
}

static void prepare(void *nothing)
{
	known.service = xpc_connection_create_mach_service(PASTEBOARD_SERVICE, NULL, 0);
	xpc_connection_set_event_handler(known.service, ^(xpc_object_t event) { heard(event); });
	xpc_connection_activate(known.service);
}

static xpc_object_t question_of(const char *what, const char *name, uint64_t count)
{
	xpc_object_t question = xpc_dictionary_create_empty();

	xpc_dictionary_set_string(question, PASTEBOARD_ASK, what);
	xpc_dictionary_set_string(question, PASTEBOARD_NAME, name);
	xpc_dictionary_set_uint64(question, PASTEBOARD_COUNT, count);
	return question;
}

// Takes the question. The answer, or NULL with an error.
static xpc_object_t asked(xpc_object_t question, int *error)
{
	dispatch_once_f(&known.once, NULL, prepare);
	xpc_object_t answer = xpc_connection_send_message_with_reply_sync(known.service, question);
	// The service ended before it answered. The new one has no generation that it could take this for.
	if (answer == XPC_ERROR_CONNECTION_INTERRUPTED) {
		answer = xpc_connection_send_message_with_reply_sync(known.service, question);
	}
	xpc_release(question);
	*error = xpc_is(answer, XPC_TYPE_DICTIONARY) ? (int)xpc_dictionary_get_int64(answer, PASTEBOARD_ERROR) : EPIPE;
	if (*error != 0) {
		xpc_release(answer);
		return NULL;
	}
	return answer;
}

int xpc_pasteboard_begin(const char *name, xpc_pasteboard_provide_t provide, xpc_pasteboard_ended_t ended,
    uint64_t *count)
{
	struct generation *it = calloc(1, sizeof(*it));
	int error;

	if (it == NULL || (it->name = strdup(name)) == NULL) {
		free(it);
		return ENOMEM;
	}
	it->provide = provide != NULL ? Block_copy(provide) : NULL;
	pthread_mutex_lock(&known.lock);
	xpc_object_t answer = asked(question_of(PASTEBOARD_BEGIN, name, 0), &error);
	if (answer != NULL) {
		it->ended = ended != NULL ? Block_copy(ended) : NULL;
		*count = it->count = xpc_dictionary_get_uint64(answer, PASTEBOARD_COUNT);
		it->next = known.all;
		known.all = it;
		xpc_release(answer);
	}
	pthread_mutex_unlock(&known.lock);
	if (answer == NULL) {
		forget(it);
	}
	return error;
}

int xpc_pasteboard_add_item(const char *name, uint64_t count, uint64_t *item)
{
	int error;
	xpc_object_t answer = asked(question_of(PASTEBOARD_ADD, name, count), &error);

	if (answer != NULL) {
		*item = xpc_dictionary_get_uint64(answer, PASTEBOARD_ITEM);
		xpc_release(answer);
	}
	return error;
}

int xpc_pasteboard_set(const char *name, uint64_t count, uint64_t item, const char *type, xpc_object_t data,
    uint64_t flags)
{
	int error;
	xpc_object_t question = question_of(PASTEBOARD_SET, name, count);

	xpc_dictionary_set_uint64(question, PASTEBOARD_ITEM, item);
	xpc_dictionary_set_string(question, PASTEBOARD_TYPE, type);
	xpc_dictionary_set_value(question, PASTEBOARD_DATA, data);
	xpc_dictionary_set_uint64(question, PASTEBOARD_FLAGS, flags);
	xpc_object_t answer = asked(question, &error);
	if (answer != NULL) {
		xpc_release(answer);
	}
	return error;
}

static xpc_object_t listed(const char *name, bool whole, uint64_t *count, int *error)
{
	xpc_object_t question = question_of(PASTEBOARD_LIST, name, 0);

	xpc_dictionary_set_bool(question, PASTEBOARD_ITEMS, whole);
	xpc_object_t answer = asked(question, error), items = NULL;
	*count = 0;
	if (answer != NULL) {
		*count = xpc_dictionary_get_uint64(answer, PASTEBOARD_COUNT);
		items = xpc_dictionary_get_array(answer, PASTEBOARD_ITEMS);
		items = items != NULL ? xpc_retain(items) : xpc_array_create_empty();
		xpc_release(answer);
	}
	return items;
}

int xpc_pasteboard_get_count(const char *name, uint64_t *count)
{
	int error;
	xpc_object_t items = listed(name, false, count, &error);

	if (items != NULL) {
		xpc_release(items);
	}
	return error;
}

xpc_object_t xpc_pasteboard_copy_items(const char *name, uint64_t *count, int *error)
{
	int its;

	return listed(name, true, count, error != NULL ? error : &its);
}

xpc_object_t xpc_pasteboard_copy_data(const char *name, uint64_t count, uint64_t item, const char *type, int *error)
{
	xpc_object_t data = NULL;
	int its;

	for (int turn = 0; turn < 2; turn++) {
		xpc_object_t question = question_of(PASTEBOARD_READ, name, count);
		xpc_dictionary_set_uint64(question, PASTEBOARD_ITEM, item);
		xpc_dictionary_set_string(question, PASTEBOARD_TYPE, type);
		xpc_object_t answer = asked(question, &its);
		if (answer != NULL) {
			data = xpc_dictionary_get_value(answer, PASTEBOARD_DATA);
			data = data != NULL ? xpc_retain(data) : NULL;
			xpc_release(answer);
		}
		if (its != EINPROGRESS) {
			break;
		}
		// This program promised it. Here and now, since the thread may be the one its owner works on.
		if (turn == 0) {
			provide(name, count, item, type);
		} else {
			its = ENOENT;
		}
	}
	if (error != NULL) {
		*error = its;
	}
	return data;
}

int xpc_pasteboard_remove(const char *name)
{
	int error;
	xpc_object_t answer = asked(question_of(PASTEBOARD_REMOVE, name, 0), &error);

	if (answer != NULL) {
		xpc_release(answer);
	}
	return error;
}
