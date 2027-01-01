// SPDX-License-Identifier: Apache-2.0
// Services by their names. This program is launchd too: it has the names, and answers who asks for one.
#include <bench.h>
#include <pthread.h>
#include <servers/bootstrap.h>
#include <stdlib.h>
#include <string.h>
#include <xpc/private.h>

// The one service there is. launchd keeps its port while nobody receives at it.
static mach_port_t its_port;
static int looked_up;

static void *launchd(void *nothing)
{
	xpc_object_t message;

	while (xpc_port_receive(bootstrap_port, &message, NULL) == KERN_SUCCESS) {
		xpc_object_t answer = xpc_dictionary_create_reply(message);
		const char *ask = xpc_dictionary_get_string(message, "ask"), *name = xpc_dictionary_get_string(message, "name");
		audit_token_t sender;
		xpc_dictionary_get_audit_token(message, &sender);
		CHECK(sender.val[5] != 0);
		if (strcmp(name, "org.example.adds") != 0) {
			xpc_dictionary_set_int64(answer, "error", BOOTSTRAP_UNKNOWN_SERVICE);
		} else if (!strcmp(ask, "check in")) {
			mach_port_t port;
			mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port);
			mach_port_insert_right(mach_task_self(), port, port, MACH_MSG_TYPE_MAKE_SEND);
			its_port = port;
			xpc_dictionary_set_mach_recv(answer, "port", port);
		} else {
			looked_up++;
			xpc_dictionary_set_mach_send(answer, "port", its_port);
		}
		CHECK(xpc_port_answer(answer) == KERN_SUCCESS);
		xpc_release(answer);
		xpc_release(message);
	}
	return nothing;
}

static xpc_connection_t start_service(dispatch_queue_t queue, int64_t adds)
{
	xpc_connection_t service =
	    xpc_connection_create_mach_service("org.example.adds", queue, XPC_CONNECTION_MACH_SERVICE_LISTENER);

	xpc_connection_set_event_handler(service, ^(xpc_object_t what) {
		if (xpc_get_type(what) != XPC_TYPE_CONNECTION) {
			return;
		}
		xpc_connection_t peer = (xpc_connection_t)what;
		xpc_connection_set_event_handler(peer, ^(xpc_object_t message) {
			if (xpc_get_type(message) != XPC_TYPE_DICTIONARY) {
				return;
			}
			if (xpc_dictionary_get_bool(message, "end")) {
				xpc_connection_cancel(service);
				xpc_connection_cancel(peer);
				return;
			}
			xpc_object_t answer = xpc_dictionary_create_reply(message);
			xpc_dictionary_set_int64(answer, "sum", xpc_dictionary_get_int64(message, "number") + adds);
			xpc_connection_send_message(peer, answer);
			xpc_release(answer);
		});
		xpc_connection_resume(peer);
	});
	xpc_connection_resume(service);
	return service;
}

static int64_t sum_of(xpc_connection_t client, int64_t number)
{
	xpc_object_t message = xpc_dictionary_create_empty();

	xpc_dictionary_set_int64(message, "number", number);
	xpc_object_t answer = xpc_connection_send_message_with_reply_sync(client, message);
	int64_t sum = xpc_get_type(answer) == XPC_TYPE_DICTIONARY ? xpc_dictionary_get_int64(answer, "sum") : -1;
	xpc_release(answer);
	xpc_release(message);
	return sum;
}

// Messages that no library made: too short, of more rights than there are, and a notice that is not the kernel's.
static void send_nonsense(mach_port_t port)
{
	struct {
		mach_msg_header_t header;
		uint32_t words[8];
	} message;
	const mach_msg_id_t numbers[] = {0x47580001, 0x47580002, 0x47580003, MACH_NOTIFY_DEAD_NAME, 5};

	for (size_t at = 0; at < 2 * sizeof(numbers) / sizeof(numbers[0]); at++) {
		bool is_long = at % 2;
		memset(&message, 0xFF, sizeof(message));
		message.header = (mach_msg_header_t){
		    .msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0),
		    .msgh_size = is_long ? sizeof(message) : sizeof(message.header),
		    .msgh_remote_port = port,
		    .msgh_id = numbers[at / 2],
		};
		SAME(mach_msg(&message.header, MACH_SEND_MSG, message.header.msgh_size, 0, 0, 0, 0), KERN_SUCCESS);
	}
}

int bench_main(void)
{
	mach_port_t port;

	// Without launchd there is no service.
	bootstrap_port = MACH_PORT_NULL;
	CHECK(bootstrap_look_up(bootstrap_port, "org.example.adds", &port) == BOOTSTRAP_UNKNOWN_SERVICE && port == 0);

	pthread_t thread;
	mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &bootstrap_port);
	mach_port_insert_right(mach_task_self(), bootstrap_port, bootstrap_port, MACH_MSG_TYPE_MAKE_SEND);
	pthread_create(&thread, NULL, launchd, NULL);
	CHECK(bootstrap_look_up(bootstrap_port, "org.example.none", &port) == BOOTSTRAP_UNKNOWN_SERVICE && port == 0);

	dispatch_queue_t queue = dispatch_queue_create("service", DISPATCH_QUEUE_SERIAL);
	xpc_connection_t service = start_service(queue, 1);
	CHECK(!strcmp(xpc_connection_get_name(service), "org.example.adds"));
	// It has its port before anyone asks.
	dispatch_semaphore_t known = dispatch_semaphore_create(0), happened = dispatch_semaphore_create(0);
	xpc_connection_send_barrier(service, ^{ dispatch_semaphore_signal(known); });
	dispatch_semaphore_wait(known, DISPATCH_TIME_FOREVER);

	__block int interrupted = 0, invalid = 0;
	xpc_connection_t client = xpc_connection_create_mach_service("org.example.adds", NULL, 0);
	xpc_connection_set_event_handler(client, ^(xpc_object_t what) {
		interrupted += what == XPC_ERROR_CONNECTION_INTERRUPTED;
		invalid += what == XPC_ERROR_CONNECTION_INVALID;
		dispatch_semaphore_signal(happened);
	});
	xpc_connection_resume(client);
	SAME(sum_of(client, 1), 2);
	SAME(sum_of(client, 2), 3);
	SAME(looked_up, 1);

	CHECK(bootstrap_look_up(bootstrap_port, "org.example.adds", &port) == KERN_SUCCESS);
	send_nonsense(port);
	SAME(sum_of(client, 3), 4);
	SAME(looked_up, 2);

	// The service ends and comes again. The same connection finds the new one.
	xpc_object_t end = xpc_dictionary_create_empty();
	xpc_dictionary_set_bool(end, "end", true);
	xpc_connection_send_message(client, end);
	xpc_release(end);
	dispatch_semaphore_wait(happened, DISPATCH_TIME_FOREVER);
	CHECK(interrupted == 1 && invalid == 0);
	xpc_release((xpc_object_t)service);
	service = start_service(queue, 10);
	xpc_connection_send_barrier(service, ^{ dispatch_semaphore_signal(known); });
	dispatch_semaphore_wait(known, DISPATCH_TIME_FOREVER);
	SAME(sum_of(client, 1), 11);
	SAME(looked_up, 3);
	xpc_connection_cancel(client);
	dispatch_semaphore_wait(happened, DISPATCH_TIME_FOREVER);
	CHECK(interrupted == 1 && invalid == 1);
	xpc_release((xpc_object_t)client);

	// Nobody has this name.
	client = xpc_connection_create_mach_service("org.example.none", NULL, 0);
	xpc_connection_set_event_handler(client, ^(xpc_object_t what) {
		invalid += what == XPC_ERROR_CONNECTION_INVALID;
		dispatch_semaphore_signal(happened);
	});
	xpc_connection_resume(client);
	SAME(sum_of(client, 1), -1);
	dispatch_semaphore_wait(happened, DISPATCH_TIME_FOREVER);
	SAME(invalid, 2);
	xpc_release((xpc_object_t)client);
	return bench_wrong;
}
