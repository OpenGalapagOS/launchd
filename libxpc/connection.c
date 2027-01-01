// SPDX-License-Identifier: Apache-2.0
// Connections. One that begins asks for the port of the service, and sends it a hello with two rights: to receive
// at a new port, which is the service's end of the connection, and to send to its own. When either is gone, the
// kernel tells the other.
//
// A connection has two queues. What happens to it is done on `events`, one thing after another, and the handler is
// called there. What it sends goes through `sends`, which knows the port to send to. `events` may wait for `sends`,
// and never the other way.
#include "messages.h"
#include <Block.h>
#include <mach/mach_error.h>
#include <os/lock.h>
#include <servers/bootstrap.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

// One who waits for an answer, at a port of its own.
struct waiting {
	struct waiting *next;
	mach_port_t port;
	dispatch_source_t source; // NULL for a thread that waits itself
	dispatch_queue_t queue;
	xpc_handler_t handler;
};

struct _xpc_connection_s {
	struct value head;
	char *name;
	uint64_t flags;
	bool listens;
	dispatch_queue_t events, sends, target;
	dispatch_source_t source; // of `in`
	mach_port_t service;      // where the hello goes, of an endpoint
	mach_port_t in, out;      // `out` belongs to `sends`, and so does:
	bool was_connected;
	void *context;
	xpc_finalizer_t finalizer;
	audit_token_t other;
	atomic_bool began, is_cancelled, is_over;
	os_unfair_lock lock; // of what follows
	xpc_handler_t handler;
	struct waiting *waiting;
};

static xpc_connection_t checked(xpc_connection_t connection)
{
	if (!xpc_is((xpc_object_t)connection, XPC_TYPE_CONNECTION)) {
		xpc_misused("a function for a connection was given another value");
	}
	return connection;
}

static void drop(mach_port_t port)
{
	if (port != MACH_PORT_NULL) {
		mach_port_deallocate(mach_task_self(), port);
	}
}

static void receive_no_more(mach_port_t port)
{
	mach_port_mod_refs(mach_task_self(), port, MACH_PORT_RIGHT_RECEIVE, -1);
}

static mach_port_t place_for_messages(uint32_t more)
{
	mach_port_options_t options = {.mpl.mpl_qlimit = 16, .flags = MPO_QLIMIT | more};

	return xpc_new_port(&options);
}

static xpc_connection_t made(const char *name, dispatch_queue_t target, uint64_t flags)
{
	xpc_connection_t it = xpc_new(XPC_TYPE_CONNECTION, sizeof(*it));

	it->name = name ? strdup(name) : NULL;
	it->flags = flags;
	it->lock = OS_UNFAIR_LOCK_INIT;
	it->target = target ? target : dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0);
	dispatch_retain(it->target);
	// Until it is activated it waits, and can get another target.
	it->events = dispatch_queue_create_with_target("xpc.events",
	    dispatch_queue_attr_make_initially_inactive(DISPATCH_QUEUE_SERIAL), it->target);
	it->sends = dispatch_queue_create("xpc.sends", DISPATCH_QUEUE_SERIAL);
	dispatch_suspend(it->sends);
	return it;
}

xpc_connection_t xpc_connection_create(const char *name, dispatch_queue_t target)
{
	xpc_connection_t it = made(name, target, 0);

	if (name == NULL) {
		it->listens = true;
		it->in = place_for_messages(0);
	}
	return it;
}

xpc_connection_t xpc_connection_create_mach_service(const char *name, dispatch_queue_t target, uint64_t flags)
{
	xpc_connection_t it = made(name, target, flags);

	it->listens = (flags & XPC_CONNECTION_MACH_SERVICE_LISTENER) != 0;
	return it;
}

xpc_connection_t xpc_connection_create_from_endpoint(xpc_endpoint_t endpoint)
{
	if (!xpc_is((xpc_object_t)endpoint, XPC_TYPE_ENDPOINT)) {
		xpc_misused("a connection cannot be made of this value");
	}
	xpc_connection_t it = made(NULL, NULL, 0);
	it->service = xpc_kept_port(((struct right *)endpoint)->port);
	return it;
}

// The last who knew it is gone. It never began, or it is over.
void xpc_end_connection(xpc_object_t object)
{
	xpc_connection_t it = (xpc_connection_t)object;

	if (it->finalizer != NULL) {
		it->finalizer(it->context);
	}
	if (!it->began) {
		dispatch_activate(it->events);
		dispatch_resume(it->sends);
		if (it->in != MACH_PORT_NULL) {
			receive_no_more(it->in);
		}
	}
	drop(it->out);
	drop(it->service);
	if (it->handler != NULL) {
		Block_release(it->handler);
	}
	dispatch_release(it->events);
	dispatch_release(it->sends);
	dispatch_release(it->target);
	free(it->name);
}

// Calls the handler, on `events`.
static void tell(xpc_connection_t it, xpc_object_t what)
{
	os_unfair_lock_lock(&it->lock);
	xpc_handler_t handler = it->handler ? Block_copy(it->handler) : NULL;
	os_unfair_lock_unlock(&it->lock);
	if (handler != NULL) {
		handler(what);
		Block_release(handler);
	}
}

static void tell_error(xpc_connection_t it, const struct _xpc_dictionary_s *error) { tell(it, (xpc_object_t)error); }

// Waiting for answers.

static struct waiting *wait_for_answer(xpc_connection_t it, dispatch_queue_t queue, xpc_handler_t handler)
{
	mach_port_options_t options = {.mpl.mpl_qlimit = 1, .flags = MPO_QLIMIT};
	struct waiting *one = calloc(1, sizeof(*one));

	if (one == NULL) {
		xpc_misused("no memory to wait for an answer");
	}
	one->port = xpc_new_port(&options);
	if (handler != NULL) {
		one->queue = queue ? queue : it->target;
		dispatch_retain(one->queue);
		one->handler = Block_copy(handler);
	}
	os_unfair_lock_lock(&it->lock);
	one->next = it->waiting;
	it->waiting = one;
	os_unfair_lock_unlock(&it->lock);
	return one;
}

// Whoever takes one off the list has to end it. Whether it was there.
static bool take_off(xpc_connection_t it, struct waiting *one)
{
	struct waiting **at = &it->waiting;

	os_unfair_lock_lock(&it->lock);
	while (*at != NULL && *at != one) {
		at = &(*at)->next;
	}
	bool was = *at != NULL;
	if (was) {
		*at = one->next;
	}
	os_unfair_lock_unlock(&it->lock);
	return was;
}

static void end_waiting(struct waiting *one)
{
	if (one->handler != NULL) {
		Block_release(one->handler);
		dispatch_release(one->queue);
	}
	free(one);
}

// Ends one that is off the list, without an answer.
static void fail_waiting(struct waiting *one, const struct _xpc_dictionary_s *error)
{
	if (one->handler == NULL) {
		receive_no_more(one->port); // Its thread wakes up, and does the rest.
		return;
	}
	dispatch_async(one->queue, ^{
		one->handler((xpc_object_t)error);
		if (one->source != NULL) {
			dispatch_source_cancel(one->source);
		} else {
			receive_no_more(one->port);
			end_waiting(one);
		}
	});
}

static const struct _xpc_dictionary_s *why(xpc_connection_t it)
{
	return it->is_over || it->is_cancelled ? &_xpc_error_connection_invalid : &_xpc_error_connection_interrupted;
}

// Makes the message that came the answer, or an error where the other one let go of the question.
static xpc_object_t answer_of(xpc_connection_t it, struct received *got)
{
	if (got->message == NULL) {
		return (xpc_object_t)why(it);
	}
	struct origin *origin = ((struct _xpc_dictionary_s *)got->message)->origin;
	origin->remote = (xpc_connection_t)xpc_retain((xpc_object_t)it);
	return got->message;
}

static void listen_for_answer(xpc_connection_t it, struct waiting *one)
{
	one->source = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, one->port, 0, one->queue);
	xpc_retain((xpc_object_t)it);
	dispatch_source_set_event_handler(one->source, ^{
		struct received got;
		if (!take_off(it, one)) {
			return;
		}
		if (xpc_receive(one->port, MACH_RCV_TIMEOUT, &got) == MACH_RCV_TIMED_OUT) {
			os_unfair_lock_lock(&it->lock);
			one->next = it->waiting;
			it->waiting = one;
			os_unfair_lock_unlock(&it->lock);
			return;
		}
		xpc_object_t answer = answer_of(it, &got);
		one->handler(answer);
		xpc_release(answer);
		dispatch_source_cancel(one->source);
	});
	dispatch_source_set_cancel_handler(one->source, ^{
		receive_no_more(one->port);
		dispatch_release(one->source);
		end_waiting(one);
		xpc_release((xpc_object_t)it);
	});
	dispatch_activate(one->source);
}

// The end, on `events`.
static void finish(xpc_connection_t it)
{
	if (atomic_exchange(&it->is_over, true)) {
		return;
	}
	dispatch_sync(it->sends, ^{
		drop(it->out);
		it->out = MACH_PORT_NULL;
	});
	if (it->source != NULL) {
		dispatch_source_cancel(it->source);
	} else if (it->in != MACH_PORT_NULL) {
		receive_no_more(it->in);
	}
	os_unfair_lock_lock(&it->lock);
	struct waiting *one = it->waiting, *next;
	it->waiting = NULL;
	os_unfair_lock_unlock(&it->lock);
	for (; one != NULL; one = next) {
		next = one->next;
		fail_waiting(one, &_xpc_error_connection_invalid);
	}
	tell_error(it, &_xpc_error_connection_invalid);
	// The handler may know the connection, and would keep it.
	xpc_connection_set_event_handler(it, NULL);
	xpc_release((xpc_object_t)it);
}

// Somebody else may end it first, and then nobody keeps it.
static void finish_later(xpc_connection_t it)
{
	xpc_retain((xpc_object_t)it);
	dispatch_async(it->events, ^{
		finish(it);
		xpc_release((xpc_object_t)it);
	});
}

// What the kernel says: the port to send to is gone. On `events`.
static void lost(xpc_connection_t it, mach_port_t gone)
{
	__block bool was = false;

	dispatch_sync(it->sends, ^{
		was = it->out == gone && gone != MACH_PORT_NULL;
		if (was) {
			drop(it->out);
			it->out = MACH_PORT_NULL;
		}
	});
	if (!was) {
		return;
	}
	if (it->name != NULL && !it->listens) {
		// launchd starts the service again when the next message asks for it.
		tell_error(it, &_xpc_error_connection_interrupted);
	} else {
		finish(it);
	}
}

// Somebody said hello to a listener.
static void greeted(xpc_connection_t listener, struct received *got)
{
	mach_port_t in = xpc_dictionary_extract_mach_recv(got->message, "in");
	mach_port_t out = xpc_dictionary_copy_mach_send(got->message, "out");

	if (in == MACH_PORT_NULL || out == MACH_PORT_NULL) {
		if (in != MACH_PORT_NULL) {
			receive_no_more(in);
		}
		drop(out);
		return;
	}
	xpc_connection_t it = made(NULL, listener->target, 0);
	it->in = in;
	it->out = out;
	it->was_connected = true;
	it->other = got->sender;
	tell(listener, (xpc_object_t)it);
	xpc_release((xpc_object_t)it);
}

static void came(xpc_connection_t it)
{
	struct received got;

	// Not all at once, so that others of the same target have their turn.
	for (int count = 0; count < 16 && !it->is_over && !it->is_cancelled; count++) {
		if (xpc_receive(it->in, MACH_RCV_TIMEOUT, &got) != KERN_SUCCESS) {
			return;
		}
		if (got.gone != MACH_PORT_NULL) {
			lost(it, got.gone);
		} else if (got.message != NULL && it->listens && got.number == SAYS_HELLO) {
			greeted(it, &got);
		} else if (got.message != NULL && !it->listens && got.number == SAYS_MESSAGE) {
			it->other = got.sender;
			struct origin *origin = ((struct _xpc_dictionary_s *)got.message)->origin;
			origin->remote = (xpc_connection_t)xpc_retain((xpc_object_t)it);
			tell(it, got.message);
		}
		if (got.message != NULL) {
			xpc_release(got.message);
		}
		if (got.returned != MACH_PORT_NULL) {
			receive_no_more(got.returned); // Nobody here asks for that.
		}
	}
}

static void listen(xpc_connection_t it)
{
	mach_port_t in = it->in;

	it->source = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, in, 0, it->events);
	xpc_retain((xpc_object_t)it);
	dispatch_source_set_event_handler(it->source, ^{ came(it); });
	dispatch_source_set_cancel_handler(it->source, ^{
		receive_no_more(in);
		dispatch_release(it->source);
		xpc_release((xpc_object_t)it);
	});
	dispatch_activate(it->source);
}

// Asks the kernel to say at `in` when the port to send to is gone. It says so at once if it is already.
static void watch_out(xpc_connection_t it)
{
	mach_port_t before = MACH_PORT_NULL;

	mach_port_request_notification(mach_task_self(), it->out, MACH_NOTIFY_DEAD_NAME, 1, it->in,
	    MACH_MSG_TYPE_MAKE_SEND_ONCE, &before);
	drop(before);
}

// Says hello to the service, on `sends`. Whether there is one.
static bool connect_to_service(xpc_connection_t it)
{
	mach_port_t service = it->service;

	it->was_connected = true;
	if (service == MACH_PORT_NULL && bootstrap_look_up(bootstrap_port, it->name, &service) != KERN_SUCCESS) {
		return false;
	}
	bool is_first = it->in == MACH_PORT_NULL;
	if (is_first) {
		it->in = place_for_messages(0);
	}
	mach_port_t theirs = place_for_messages(MPO_INSERT_SEND_RIGHT), mine = it->in;
	mach_port_insert_right(mach_task_self(), mine, mine, MACH_MSG_TYPE_MAKE_SEND);
	xpc_object_t hello = xpc_dictionary_create_empty();
	xpc_dictionary_set_mach_send(hello, "out", mine);
	xpc_dictionary_set_mach_recv(hello, "in", theirs);
	drop(mine);
	struct packed packed = xpc_pack(hello);
	packed.number = SAYS_HELLO;
	kern_return_t result = xpc_send_packed(&packed, service, MACH_PORT_NULL);
	xpc_end_packed(&packed);
	xpc_release(hello);
	if (service != it->service) {
		drop(service);
	}
	// If the hello did not go, the port went with it, and the kernel says that it is gone.
	it->out = theirs;
	if (is_first) {
		listen(it);
	}
	watch_out(it);
	return result == KERN_SUCCESS || it->name != NULL;
}

// Before the first message, and again when a service that has a name was lost.
static void connect_if_needed(xpc_connection_t it)
{
	if (it->out == MACH_PORT_NULL && (it->name != NULL || !it->was_connected) && !connect_to_service(it)) {
		finish_later(it);
	}
}

static void begin(xpc_connection_t it)
{
	xpc_retain((xpc_object_t)it); // until it is over
	dispatch_resume(it->sends);
	if (it->in != MACH_PORT_NULL) {
		listen(it);
		if (!it->listens) {
			watch_out(it);
		}
		return;
	}
	dispatch_async(it->sends, ^{
		if (it->is_cancelled) {
			return;
		}
		if (it->listens && bootstrap_check_in(bootstrap_port, it->name, &it->in) == KERN_SUCCESS) {
			listen(it);
		} else if (it->listens) {
			finish_later(it);
		} else {
			connect_if_needed(it);
		}
	});
}

void xpc_connection_resume(xpc_connection_t connection)
{
	xpc_connection_t it = checked(connection);

	if (!atomic_exchange(&it->began, true)) {
		begin(it);
		dispatch_activate(it->events);
	} else {
		dispatch_resume(it->events);
	}
}

void xpc_connection_activate(xpc_connection_t connection)
{
	if (!checked(connection)->began) {
		xpc_connection_resume(connection);
	}
}

void xpc_connection_suspend(xpc_connection_t connection) { dispatch_suspend(checked(connection)->events); }

void xpc_connection_cancel(xpc_connection_t connection)
{
	xpc_connection_t it = checked(connection);

	if (!atomic_exchange(&it->is_cancelled, true)) {
		finish_later(it);
	}
}

void xpc_connection_set_event_handler(xpc_connection_t connection, xpc_handler_t handler)
{
	xpc_connection_t it = checked(connection);
	xpc_handler_t its = handler ? Block_copy(handler) : NULL;

	os_unfair_lock_lock(&it->lock);
	xpc_handler_t old = it->handler;
	it->handler = its;
	os_unfair_lock_unlock(&it->lock);
	if (old != NULL) {
		Block_release(old);
	}
}

void xpc_connection_set_target_queue(xpc_connection_t connection, dispatch_queue_t target)
{
	xpc_connection_t it = checked(connection);
	dispatch_queue_t old = it->target;

	it->target = target ? target : dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0);
	dispatch_retain(it->target);
	dispatch_set_target_queue(it->events, it->target);
	dispatch_release(old);
}

// Sends one message, on `sends`.
static void send_now(xpc_connection_t it, struct packed *packed, struct waiting *one)
{
	kern_return_t result = MACH_SEND_INVALID_DEST;

	if (!it->is_over && !it->is_cancelled) {
		if (packed->answer_to == MACH_PORT_NULL) {
			connect_if_needed(it);
		}
		if (it->out != MACH_PORT_NULL || packed->answer_to != MACH_PORT_NULL) {
			result = xpc_send_packed(packed, it->out, one ? one->port : MACH_PORT_NULL);
		}
	}
	xpc_end_packed(packed);
	if (one != NULL && result != KERN_SUCCESS && take_off(it, one)) {
		fail_waiting(one, it->name != NULL ? why(it) : &_xpc_error_connection_invalid);
	}
}

static void send_later(xpc_connection_t it, xpc_object_t message, struct waiting *one)
{
	__block struct packed packed = xpc_pack(message);

	xpc_retain((xpc_object_t)it);
	dispatch_async(it->sends, ^{
		send_now(it, &packed, one);
		xpc_release((xpc_object_t)it);
	});
}

static xpc_connection_t sending(xpc_connection_t connection)
{
	if (checked(connection)->listens) {
		xpc_misused("a connection that listens has nobody to send to");
	}
	return connection;
}

void xpc_connection_send_message(xpc_connection_t connection, xpc_object_t message)
{
	send_later(sending(connection), message, NULL);
}

void xpc_connection_send_barrier(xpc_connection_t connection, dispatch_block_t barrier)
{
	xpc_connection_t it = checked(connection);

	xpc_retain((xpc_object_t)it);
	dispatch_async(it->sends, ^{
		dispatch_async(it->target, barrier);
		xpc_release((xpc_object_t)it);
	});
}

void xpc_connection_send_message_with_reply(xpc_connection_t connection, xpc_object_t message,
    dispatch_queue_t queue, xpc_handler_t handler)
{
	xpc_connection_t it = sending(connection);
	struct waiting *one = wait_for_answer(it, queue, handler);

	listen_for_answer(it, one);
	send_later(it, message, one);
}

xpc_object_t xpc_connection_send_message_with_reply_sync(xpc_connection_t connection, xpc_object_t message)
{
	xpc_connection_t it = sending(connection);
	struct waiting *one = wait_for_answer(it, NULL, NULL);
	__block struct packed packed = xpc_pack(message);
	struct received got = {};

	if (!it->began) {
		xpc_misused("a message cannot be answered before the connection is resumed");
	}
	dispatch_sync(it->sends, ^{ send_now(it, &packed, one); });
	kern_return_t result = xpc_receive(one->port, 0, &got);
	if (take_off(it, one)) {
		receive_no_more(one->port);
	}
	end_waiting(one);
	return result == KERN_SUCCESS ? answer_of(it, &got) : (xpc_object_t)why(it);
}

const char *xpc_connection_get_name(xpc_connection_t connection) { return checked(connection)->name; }
void xpc_connection_get_audit_token(xpc_connection_t connection, audit_token_t *token)
{
	*token = checked(connection)->other;
}
uid_t xpc_connection_get_euid(xpc_connection_t connection) { return checked(connection)->other.val[1]; }
gid_t xpc_connection_get_egid(xpc_connection_t connection) { return checked(connection)->other.val[2]; }
pid_t xpc_connection_get_pid(xpc_connection_t connection) { return (pid_t)checked(connection)->other.val[5]; }
au_asid_t xpc_connection_get_asid(xpc_connection_t connection)
{
	return (au_asid_t)checked(connection)->other.val[6];
}
void xpc_connection_set_context(xpc_connection_t connection, void *context) { checked(connection)->context = context; }
void *xpc_connection_get_context(xpc_connection_t connection) { return checked(connection)->context; }
void xpc_connection_set_finalizer_f(xpc_connection_t connection, xpc_finalizer_t finalizer)
{
	checked(connection)->finalizer = finalizer;
}

xpc_endpoint_t xpc_endpoint_create(xpc_connection_t connection)
{
	xpc_connection_t it = checked(connection);
	struct right *made = xpc_new(XPC_TYPE_ENDPOINT, sizeof(*made));

	if (!it->listens || it->in == MACH_PORT_NULL) {
		xpc_misused("only a connection that listens has an endpoint");
	}
	mach_port_insert_right(mach_task_self(), it->in, it->in, MACH_MSG_TYPE_MAKE_SEND);
	made->port = it->in;
	return (xpc_endpoint_t)made;
}

void xpc_dictionary_set_connection(xpc_object_t dictionary, const char *key, xpc_connection_t connection)
{
	xpc_object_t endpoint = (xpc_object_t)xpc_endpoint_create(connection);

	xpc_dictionary_set_value(dictionary, key, endpoint);
	xpc_release(endpoint);
}

void xpc_array_set_connection(xpc_object_t array, size_t index, xpc_connection_t connection)
{
	xpc_object_t endpoint = (xpc_object_t)xpc_endpoint_create(connection);

	xpc_array_set_value(array, index, endpoint);
	xpc_release(endpoint);
}

xpc_connection_t xpc_dictionary_create_connection(xpc_object_t dictionary, const char *key)
{
	xpc_object_t value = xpc_dictionary_get_value(dictionary, key);

	return xpc_is(value, XPC_TYPE_ENDPOINT) ? xpc_connection_create_from_endpoint((xpc_endpoint_t)value) : NULL;
}

xpc_connection_t xpc_array_create_connection(xpc_object_t array, size_t index)
{
	xpc_object_t value = xpc_array_get_value(array, index);

	return xpc_is(value, XPC_TYPE_ENDPOINT) ? xpc_connection_create_from_endpoint((xpc_endpoint_t)value) : NULL;
}

void xpc_main(xpc_connection_handler_t handler)
{
	const char *name = getenv("XPC_SERVICE_NAME");

	if (name == NULL) {
		xpc_misused("launchd did not start this program as a service");
	}
	xpc_connection_t it = xpc_connection_create_mach_service(name, dispatch_get_main_queue(),
	    XPC_CONNECTION_MACH_SERVICE_LISTENER);
	xpc_connection_set_event_handler(it, ^(xpc_object_t what) {
		if (!xpc_is(what, XPC_TYPE_CONNECTION)) {
			exit(EXIT_FAILURE); // The name is not this program's.
		}
		handler((xpc_connection_t)what);
	});
	xpc_connection_resume(it);
	dispatch_main();
}
