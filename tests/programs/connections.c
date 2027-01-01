// SPDX-License-Identifier: Apache-2.0
// Two ends of connections, in one program: messages, answers, what is beside their bytes, and the end.
#include <bench.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xpc/private.h>

static dispatch_queue_t queue;
static void wait_for(dispatch_semaphore_t done)
{
	CHECK(dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) == 0);
}

// A service that adds, echoes, keeps quiet and leaves.
static xpc_connection_t serve(void)
{
	xpc_connection_t listener = xpc_connection_create(NULL, queue);

	xpc_connection_set_event_handler(listener, ^(xpc_object_t what) {
		if (xpc_get_type(what) != XPC_TYPE_CONNECTION) {
			CHECK(what == XPC_ERROR_CONNECTION_INVALID);
			return;
		}
		xpc_connection_t peer = (xpc_connection_t)what;
		__block int64_t sum = 0;
		xpc_connection_set_event_handler(peer, ^(xpc_object_t message) {
			if (xpc_get_type(message) != XPC_TYPE_DICTIONARY) {
				CHECK(message == XPC_ERROR_CONNECTION_INVALID);
				return;
			}
			CHECK(xpc_dictionary_get_remote_connection(message) == peer);
			const char *ask = xpc_dictionary_get_string(message, "ask");
			sum += xpc_dictionary_get_int64(message, "add");
			xpc_object_t answer = xpc_dictionary_create_reply(message);
			CHECK((answer != NULL) == (strcmp(ask, "add") != 0));
			if (!strcmp(ask, "sum")) {
				xpc_dictionary_set_int64(answer, "sum", sum);
				xpc_dictionary_set_int64(answer, "pid", xpc_connection_get_pid(peer));
				CHECK(xpc_dictionary_create_reply(message) == NULL);
				xpc_connection_send_message(peer, answer);
			} else if (!strcmp(ask, "echo")) {
				xpc_dictionary_set_value(answer, "value", xpc_dictionary_get_value(message, "value"));
				xpc_connection_send_message(xpc_dictionary_get_remote_connection(answer), answer);
			} else if (!strcmp(ask, "call")) {
				xpc_object_t call = xpc_dictionary_create_empty();
				xpc_dictionary_set_string(call, "called", "yes");
				xpc_connection_send_message(peer, call);
				xpc_connection_send_message(peer, answer);
				xpc_release(call);
			} else if (!strcmp(ask, "leave")) {
				xpc_connection_cancel(peer);
			}
			if (answer != NULL) {
				xpc_release(answer);
			}
		});
		xpc_connection_resume(peer);
	});
	xpc_connection_resume(listener);
	return listener;
}

static xpc_object_t question(const char *ask)
{
	xpc_object_t made = xpc_dictionary_create_empty();

	xpc_dictionary_set_string(made, "ask", ask);
	return made;
}

int bench_main(void)
{
	queue = dispatch_queue_create("service", DISPATCH_QUEUE_SERIAL);
	xpc_connection_t listener = serve();
	xpc_endpoint_t endpoint = xpc_endpoint_create(listener);
	xpc_connection_t client = xpc_connection_create_from_endpoint(endpoint);
	dispatch_semaphore_t called = dispatch_semaphore_create(0), over = dispatch_semaphore_create(0);
	__block int invalid = 0, interrupted = 0;

	CHECK(xpc_get_type((xpc_object_t)client) == XPC_TYPE_CONNECTION && xpc_connection_get_name(client) == NULL);
	xpc_connection_set_event_handler(client, ^(xpc_object_t what) {
		if (what == XPC_ERROR_CONNECTION_INVALID) {
			invalid++;
			dispatch_semaphore_signal(over);
		} else if (what == XPC_ERROR_CONNECTION_INTERRUPTED) {
			interrupted++;
		} else {
			CHECK(!strcmp(xpc_dictionary_get_string(what, "called"), "yes"));
			CHECK(!xpc_dictionary_expects_reply(what));
			dispatch_semaphore_signal(called);
		}
	});
	// What is sent before it begins goes first. A message may be changed as soon as it was given.
	xpc_object_t add = question("add");
	for (int64_t number = 1; number <= 100; number++) {
		xpc_dictionary_set_int64(add, "add", number);
		xpc_connection_send_message(client, add);
		if (number == 50) {
			xpc_connection_resume(client);
		}
	}
	xpc_release(add);
	xpc_object_t sum = question("sum");
	xpc_object_t answer = xpc_connection_send_message_with_reply_sync(client, sum);
	CHECK(xpc_get_type(answer) == XPC_TYPE_DICTIONARY);
	SAME(xpc_dictionary_get_int64(answer, "sum"), 5050);
	SAME(xpc_dictionary_get_int64(answer, "pid"), getpid());
	xpc_release(answer);

	dispatch_semaphore_t answered = dispatch_semaphore_create(0);
	for (int count = 0; count < 20; count++) {
		xpc_connection_send_message_with_reply(client, sum, NULL, ^(xpc_object_t what) {
			SAME(xpc_dictionary_get_int64(what, "sum"), 5050);
			dispatch_semaphore_signal(answered);
		});
	}
	for (int count = 0; count < 20; count++) {
		wait_for(answered);
	}

	// A long message, with a port and a connection in it.
	size_t length = 300000;
	char *much = malloc(length);
	memset(much, 'x', length);
	mach_port_t port;
	mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port);
	mach_port_insert_right(mach_task_self(), port, port, MACH_MSG_TYPE_MAKE_SEND);
	xpc_object_t echo = question("echo"), value = xpc_dictionary_create_empty();
	xpc_dictionary_set_data(value, "much", much, length);
	xpc_dictionary_set_mach_send(value, "send", port);
	xpc_dictionary_set_mach_recv(value, "receive", port);
	xpc_dictionary_set_connection(value, "connection", listener);
	xpc_dictionary_set_value(echo, "value", value);
	answer = xpc_connection_send_message_with_reply_sync(client, echo);
	// The right to receive is not ours any more, and came back.
	SAME(xpc_dictionary_extract_mach_recv(value, "receive"), MACH_PORT_NULL);
	xpc_object_t back = xpc_dictionary_get_dictionary(answer, "value");
	size_t its = 0;
	const void *bytes = xpc_dictionary_get_data(back, "much", &its);
	CHECK(its == length && !memcmp(bytes, much, length));
	SAME(xpc_dictionary_copy_mach_send(back, "send"), port);
	SAME(xpc_dictionary_extract_mach_recv(back, "receive"), port);
	xpc_connection_t other = xpc_dictionary_create_connection(back, "connection");
	xpc_release(answer);
	xpc_release(value);
	xpc_release(echo);
	free(much);

	// The other one can ask too. Another connection to the same service has a sum of its own.
	xpc_connection_set_event_handler(other, ^(xpc_object_t what) { CHECK(what == XPC_ERROR_CONNECTION_INVALID); });
	xpc_connection_resume(other);
	answer = xpc_connection_send_message_with_reply_sync(other, sum);
	SAME(xpc_dictionary_get_int64(answer, "sum"), 0);
	xpc_release(answer);
	xpc_object_t call = question("call");
	answer = xpc_connection_send_message_with_reply_sync(client, call);
	CHECK(xpc_get_type(answer) == XPC_TYPE_DICTIONARY);
	xpc_release(answer);
	xpc_release(call);
	wait_for(called);
	dispatch_semaphore_t passed = dispatch_semaphore_create(0);
	xpc_connection_send_barrier(client, ^{ dispatch_semaphore_signal(passed); });
	wait_for(passed);

	// No answer comes: the service lets go of the question.
	xpc_object_t quiet = question("keep quiet");
	answer = xpc_connection_send_message_with_reply_sync(client, quiet);
	CHECK(answer == XPC_ERROR_CONNECTION_INTERRUPTED);
	xpc_release(quiet);
	CHECK(invalid == 0 && interrupted == 0);

	// The service ends the connection, and then nothing goes any more.
	xpc_object_t leave = question("leave");
	xpc_connection_send_message_with_reply(client, leave, queue, ^(xpc_object_t what) {
		CHECK(xpc_get_type(what) == XPC_TYPE_ERROR);
		dispatch_semaphore_signal(answered);
	});
	wait_for(answered);
	wait_for(over);
	xpc_release(leave);
	answer = xpc_connection_send_message_with_reply_sync(client, sum);
	CHECK(answer == XPC_ERROR_CONNECTION_INVALID);
	xpc_connection_send_message(client, sum);
	xpc_connection_cancel(client);
	SAME(invalid, 1);

	// This side ends one, while it waits for an answer.
	__block int gone = 0;
	xpc_connection_set_context(other, &gone);
	xpc_connection_set_finalizer_f(other, (xpc_finalizer_t)(void *)dispatch_semaphore_signal);
	xpc_connection_set_context(other, over);
	xpc_connection_cancel(other);
	xpc_release((xpc_object_t)other);
	wait_for(over);

	// Nobody is at an endpoint whose connection is gone.
	xpc_connection_cancel(listener);
	xpc_release((xpc_object_t)listener);
	dispatch_sync(queue, ^{});
	xpc_connection_t late = xpc_connection_create_from_endpoint(endpoint);
	xpc_connection_set_event_handler(late, ^(xpc_object_t what) {
		CHECK(what == XPC_ERROR_CONNECTION_INVALID);
		dispatch_semaphore_signal(over);
	});
	xpc_connection_resume(late);
	wait_for(over);
	xpc_release((xpc_object_t)late);
	xpc_release((xpc_object_t)endpoint);
	xpc_release((xpc_object_t)client);
	xpc_release(sum);
	return bench_wrong;
}
