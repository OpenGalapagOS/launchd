// SPDX-License-Identifier: Apache-2.0
// Sends what a program logs to logd (xpc/log.h).
//
// Each message goes to the kernel before the call is over, so that the last words of a program that stops are not
// lost. Nothing here waits for the service, and nothing takes a lock.
#include "log_messages.h"
#include "messages.h"
#include <pthread.h>
#include <servers/bootstrap.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <xpc/log.h>

// How long to go without the service before launchd is asked for it again.
#define PAUSE (5 * NSEC_PER_SEC)

static _Atomic mach_port_t service;
static _Atomic uint64_t lost, missed; // the messages without room, and when there was no service

void xpc_log_forget(void)
{
	atomic_store(&service, MACH_PORT_NULL);
}

static mach_port_t find(void)
{
	mach_port_t port = atomic_load(&service), none = MACH_PORT_NULL;
	uint64_t now = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW), last = atomic_load(&missed);

	// launchd cannot ask itself.
	if (port != MACH_PORT_NULL || (last != 0 && now - last < PAUSE) || getpid() == 1) {
		return port;
	}
	if (bootstrap_look_up(bootstrap_port, LOG_SERVICE, &port) != KERN_SUCCESS) {
		atomic_store(&missed, now);
		return MACH_PORT_NULL;
	}
	if (!atomic_compare_exchange_strong(&service, &none, port)) {
		mach_port_deallocate(mach_task_self(), port); // Another thread was as fast.
		port = none;
	}
	return port;
}

static void set_string(xpc_object_t message, const char *key, const char *value)
{
	if (value != NULL) {
		xpc_dictionary_set_string(message, key, value);
	}
}

bool xpc_log_send(uint8_t level, const char *subsystem, const char *category, const char *library, const char *text)
{
	mach_port_t port = find();
	uint64_t thread = 0;

	if (port == MACH_PORT_NULL) {
		return false;
	}
	xpc_object_t message = xpc_dictionary_create_empty();
	pthread_threadid_np(NULL, &thread);
	set_string(message, LOG_TEXT, text);
	set_string(message, LOG_PROGRAM, getprogname());
	set_string(message, LOG_LIBRARY, library);
	set_string(message, LOG_SUBSYSTEM, subsystem);
	set_string(message, LOG_CATEGORY, category);
	xpc_dictionary_set_uint64(message, LOG_LEVEL, level);
	xpc_dictionary_set_uint64(message, LOG_TIME, clock_gettime_nsec_np(CLOCK_REALTIME));
	xpc_dictionary_set_uint64(message, LOG_THREAD, thread);
	uint64_t before = atomic_exchange(&lost, 0);
	if (before != 0) {
		xpc_dictionary_set_uint64(message, LOG_LOST, before);
	}

	struct packed packed = xpc_pack(message);
	kern_return_t result = xpc_send_or_not(&packed, port);
	xpc_end_packed(&packed);
	xpc_release(message);
	if (result == KERN_SUCCESS) {
		return true;
	}
	atomic_fetch_add(&lost, before + 1);
	if (result != MACH_SEND_TIMED_OUT) {
		// The dead name stays, since another thread may be about to use it.
		atomic_compare_exchange_strong(&service, &port, MACH_PORT_NULL);
	}
	return result == MACH_SEND_TIMED_OUT;
}
