// SPDX-License-Identifier: Apache-2.0
// The services by their labels and their names. launchd receives at the port of each name as long as its service
// does not run: the first message makes the service begin, and waits for it. The service takes the port over when it
// checks in, and the kernel gives it back, with what nobody read, when the service is gone.
//
// Who wants something sends a dictionary with `ask` and gets one with `error`, which is 0 or a number of
// bootstrap.h or errno.h:
//   look up    name            port, to send to
//   check in   name            port, to receive at. Only for the service whose name it is, or if it is nobody's
//   load       description     (why)  from here on only for the user of launchd
//   remove, start, stop        label
//   list                       services, each with label, pid, status, runs and names
#include "system.h"
#include <Block.h>
#include <errno.h>
#include <servers/bootstrap.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// A name that a program took for itself, for as long as it runs.
struct loose {
	struct loose *next;
	char *name;
	mach_port_t port;
};

static struct service *services;
static struct loose *loose_names;
static const struct processes *processes;
static dispatch_queue_t queue;
static mach_port_t own_port, idle_ports; // the set of those at which a message makes a service begin
static dispatch_source_t timer;
static dispatch_block_t at_end;

static void step(void);

static seconds now(void) { return (seconds)clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / NSEC_PER_SEC; }

static struct service *labelled(const char *label)
{
	struct service *one = services;

	while (one != NULL && (label == NULL || strcmp(one->label, label) != 0)) {
		one = one->next;
	}
	return one;
}

static struct name *named(const char *name, struct service **whose)
{
	for (struct service *one = services; one != NULL; one = one->next) {
		for (size_t at = 0; at < one->names_count; at++) {
			if (!strcmp(one->names[at].name, name)) {
				*whose = one;
				return &one->names[at];
			}
		}
	}
	return NULL;
}

static struct loose **loose_named(const char *name)
{
	struct loose **at = &loose_names;

	while (*at != NULL && strcmp((*at)->name, name) != 0) {
		at = &(*at)->next;
	}
	return at;
}

static mach_port_t new_port(void)
{
	mach_port_options_t options = {.flags = MPO_INSERT_SEND_RIGHT | MPO_QLIMIT, .mpl.mpl_qlimit = 16};
	mach_port_t port;

	if (mach_port_construct(mach_task_self(), &options, 0, &port) != KERN_SUCCESS) {
		abort();
	}
	return port;
}

static void end_port(mach_port_t port)
{
	mach_port_mod_refs(mach_task_self(), port, MACH_PORT_RIGHT_RECEIVE, -1);
	mach_port_deallocate(mach_task_self(), port);
}

static size_t messages_at(mach_port_t port)
{
	mach_port_status_t status;
	mach_msg_type_number_t count = MACH_PORT_RECEIVE_STATUS_COUNT;

	return mach_port_get_attributes(mach_task_self(), port, MACH_PORT_RECEIVE_STATUS, (mach_port_info_t)&status,
	           &count) == KERN_SUCCESS ? status.mps_msgcount : 0;
}

// A message at one of these ports makes the service begin, if it is one that may.
static void watch_names(struct service *service)
{
	bool is_idle = service->process == 0 && !service->is_wanted && !service->is_disabled;

	for (size_t at = 0; at < service->names_count; at++) {
		struct name *name = &service->names[at];
		if (is_idle && !name->is_taken) {
			mach_port_insert_member(mach_task_self(), name->port, idle_ports);
		} else {
			mach_port_extract_member(mach_task_self(), name->port, idle_ports);
		}
	}
}

static void message_waits(void)
{
	for (struct service *one = services; one != NULL; one = one->next) {
		for (size_t at = 0; at < one->names_count; at++) {
			if (one->process == 0 && !one->names[at].is_taken && messages_at(one->names[at].port) != 0) {
				service_wanted(one);
			}
		}
	}
	step();
}

static void start(struct service *service)
{
	int error = 0;
	pid_t process = processes->start(service, own_port, &error);

	if (process != 0) {
		service_began(service, process, now());
	} else {
		service->status = error << 8;
		service_failed(service, now());
	}
}

static void forget(struct service **at)
{
	struct service *service = *at;

	*at = service->next;
	for (size_t one = 0; one < service->names_count; one++) {
		if (!service->names[one].is_taken) {
			end_port(service->names[one].port);
		} // One that is taken is ended when it comes back.
	}
	service_free(service);
}

// Does what is due for a service. Whether it is still there.
static bool step_service(struct service **at, seconds *soonest)
{
	struct service *service = *at;
	seconds when;

	if (service->calendar_count != 0 && !service->is_removed) {
		time_t is = time(NULL);
		if (service->next_moment != 0 && service->next_moment <= is) {
			service_wanted(service);
			service->next_moment = 0;
		}
		for (size_t one = 0; service->next_moment == 0 && one < service->calendar_count; one++) {
			time_t next = calendar_next(&service->calendar[one], is);
			if (next != 0 && (service->next_moment == 0 || next < service->next_moment)) {
				service->next_moment = next;
			}
		}
		if (service->next_moment != 0 && now() + (service->next_moment - is) < *soonest) {
			*soonest = now() + (service->next_moment - is);
		}
	}
	for (;;) {
		switch (service_next(service, now(), &when)) {
		case START:
			start(service);
			continue;
		case END:
			processes->signal(service->process, SIGTERM, false);
			continue;
		case KILL:
			processes->signal(service->process, SIGKILL, false);
			continue;
		case FORGET:
			forget(at);
			return false;
		case NOTHING:
			break;
		}
		break;
	}
	watch_names(service);
	*soonest = when < *soonest ? when : *soonest;
	return true;
}

static void step(void)
{
	seconds soonest = NEVER;
	bool runs = false;

	for (struct service **at = &services; *at != NULL;) {
		if (step_service(at, &soonest)) {
			runs |= (*at)->process != 0;
			at = &(*at)->next;
		}
	}
	seconds rest = soonest - now();
	dispatch_source_set_timer(timer,
	    soonest == NEVER ? DISPATCH_TIME_FOREVER
	                     : dispatch_walltime(NULL, rest > 0 ? (int64_t)(rest * NSEC_PER_SEC) + 1000000 : 0),
	    DISPATCH_TIME_FOREVER, NSEC_PER_SEC / 20);
	if (!runs && at_end != NULL) {
		dispatch_async(queue, at_end);
		Block_release(at_end);
		at_end = NULL;
	}
}

const char *system_load(xpc_object_t description)
{
	const char *why;
	struct service *service = service_create(description, &why), *other;

	if (service == NULL) {
		return why;
	}
	if (labelled(service->label) != NULL) {
		why = "there is a service with this Label";
	} else if (service->root != NULL) {
		why = "RootDirectory cannot be done yet";
	}
	for (size_t at = 0; why == NULL && at < service->names_count; at++) {
		if (named(service->names[at].name, &other) != NULL || *loose_named(service->names[at].name) != NULL) {
			why = "another service has one of its MachServices";
		}
	}
	if (why != NULL) {
		service_free(service);
		return why;
	}
	for (size_t at = 0; at < service->names_count; at++) {
		service->names[at].port = new_port();
	}
	// At the end, so that they begin in the order in which they came.
	struct service **last = &services;
	while (*last != NULL) {
		last = &(*last)->next;
	}
	*last = service;
	service_loaded(service, now());
	step();
	return NULL;
}

void system_ended(pid_t process, int status)
{
	for (struct service *one = services; one != NULL; one = one->next) {
		if (one->process == process) {
			if (!one->leaves_others) {
				processes->signal(process, SIGKILL, true); // Those that it started, and that did not leave its group.
			}
			service_ended(one, status, now());
		}
	}
	step();
}

void system_end(dispatch_block_t then)
{
	at_end = Block_copy(then);
	for (struct service *one = services; one != NULL; one = one->next) {
		service_remove(one, now());
	}
	step();
}

// The port that the receiver of a name let go of.
static void came_back(mach_port_t port)
{
	for (struct service *one = services; one != NULL; one = one->next) {
		for (size_t at = 0; at < one->names_count; at++) {
			if (one->names[at].port == port) {
				one->names[at].is_taken = false;
				if (messages_at(port) != 0 && one->process == 0) {
					service_wanted(one);
				}
				step();
				return;
			}
		}
	}
	for (struct loose **at = &loose_names; *at != NULL; at = &(*at)->next) {
		if ((*at)->port == port) {
			struct loose *gone = *at;
			*at = gone->next;
			free(gone->name);
			free(gone);
			break;
		}
	}
	end_port(port);
}

// Gives the right to receive away, and asks for it back. The port is not in the set any more.
static void hand_over(xpc_object_t answer, mach_port_t port)
{
	mach_port_t before = MACH_PORT_NULL;

	mach_port_extract_member(mach_task_self(), port, idle_ports);
	mach_port_request_notification(mach_task_self(), port, MACH_NOTIFY_PORT_DESTROYED, 0, own_port,
	    MACH_MSG_TYPE_MAKE_SEND_ONCE, &before);
	if (before != MACH_PORT_NULL) {
		mach_port_deallocate(mach_task_self(), before);
	}
	xpc_dictionary_set_mach_recv(answer, "port", port);
}

static int64_t check_in(const char *text, pid_t sender, xpc_object_t answer)
{
	struct service *whose;
	struct name *name = named(text, &whose);

	if (name != NULL) {
		if (whose->process != sender) {
			return BOOTSTRAP_NOT_PRIVILEGED;
		}
		if (name->is_taken) {
			return BOOTSTRAP_SERVICE_ACTIVE;
		}
		name->is_taken = true;
		hand_over(answer, name->port);
		return BOOTSTRAP_SUCCESS;
	}
	if (*loose_named(text) != NULL) {
		return BOOTSTRAP_SERVICE_ACTIVE;
	}
	struct loose *made = calloc(1, sizeof(*made));
	if (made == NULL || (made->name = strdup(text)) == NULL) {
		abort();
	}
	made->port = new_port();
	made->next = loose_names;
	loose_names = made;
	hand_over(answer, made->port);
	return BOOTSTRAP_SUCCESS;
}

static int64_t look_up(const char *text, xpc_object_t answer)
{
	struct service *whose;
	struct name *name = named(text, &whose);
	struct loose *loose = *loose_named(text);

	if ((name == NULL && loose == NULL) || (name != NULL && whose->is_disabled)) {
		return BOOTSTRAP_UNKNOWN_SERVICE;
	}
	xpc_dictionary_set_mach_send(answer, "port", name != NULL ? name->port : loose->port);
	return BOOTSTRAP_SUCCESS;
}

static void list(xpc_object_t answer)
{
	xpc_object_t all = xpc_array_create_empty();

	for (struct service *one = services; one != NULL; one = one->next) {
		xpc_object_t its = xpc_dictionary_create_empty(), names = xpc_array_create_empty();
		xpc_dictionary_set_string(its, "label", one->label);
		xpc_dictionary_set_int64(its, "pid", one->process);
		xpc_dictionary_set_int64(its, "status", one->status);
		xpc_dictionary_set_uint64(its, "runs", one->runs);
		for (size_t at = 0; at < one->names_count; at++) {
			xpc_array_set_string(names, XPC_ARRAY_APPEND, one->names[at].name);
		}
		xpc_dictionary_set_value(its, "names", names);
		if (one->ignored != NULL) {
			xpc_dictionary_set_string(its, "ignored", one->ignored);
		}
		xpc_array_append_value(all, its);
		xpc_release(names);
		xpc_release(its);
	}
	xpc_dictionary_set_value(answer, "services", all);
	xpc_release(all);
}

static int64_t control(const char *ask, xpc_object_t message, xpc_object_t answer)
{
	if (!strcmp(ask, "load")) {
		xpc_object_t description = xpc_dictionary_get_dictionary(message, "description");
		const char *why = description != NULL ? system_load(description) : "there is no description";
		if (why != NULL) {
			xpc_dictionary_set_string(answer, "why", why);
		}
		return why != NULL ? EINVAL : 0;
	}
	if (!strcmp(ask, "list")) {
		list(answer);
		return 0;
	}
	struct service *service = labelled(xpc_dictionary_get_string(message, "label"));
	if (strcmp(ask, "remove") != 0 && strcmp(ask, "start") != 0 && strcmp(ask, "stop") != 0) {
		return ENOSYS;
	}
	if (service == NULL || service->is_removed) {
		return ESRCH;
	}
	if (ask[0] == 'r') {
		service_remove(service, now());
	} else if (!strcmp(ask, "stop")) {
		service_stop(service, now());
	} else if (service->process == 0) {
		service_wanted(service);
	}
	step();
	return 0;
}

static void asked(void)
{
	xpc_object_t message;
	mach_port_t returned = MACH_PORT_NULL;

	if (xpc_port_receive(own_port, &message, &returned) != KERN_SUCCESS) {
		if (returned != MACH_PORT_NULL) {
			came_back(returned);
		}
		return;
	}
	const char *ask = xpc_dictionary_get_string(message, "ask"), *name = xpc_dictionary_get_string(message, "name");
	xpc_object_t answer = xpc_dictionary_create_reply(message);
	audit_token_t sender;
	xpc_dictionary_get_audit_token(message, &sender);
	uid_t user = sender.val[1];
	int64_t error = EINVAL;
	if (answer == NULL || ask == NULL) {
		// Whoever does not want to know gets nothing done.
	} else if (!strcmp(ask, "look up")) {
		error = name != NULL ? look_up(name, answer) : EINVAL;
	} else if (!strcmp(ask, "check in")) {
		error = name != NULL ? check_in(name, (pid_t)sender.val[5], answer) : EINVAL;
	} else {
		error = user == 0 || user == geteuid() ? control(ask, message, answer) : EPERM;
	}
	if (answer != NULL) {
		xpc_dictionary_set_int64(answer, "error", error);
		// What it does not take comes back to launchd, as the kernel promised.
		xpc_port_answer(answer);
		xpc_release(answer);
	}
	xpc_release(message);
}

static void listen_at(mach_port_t port, dispatch_block_t handler)
{
	dispatch_source_t source = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, port, 0, queue);

	dispatch_source_set_event_handler(source, handler);
	dispatch_activate(source); // for as long as launchd runs
}

void system_begin(const struct processes *what, dispatch_queue_t where, mach_port_t port)
{
	processes = what;
	queue = where;
	own_port = port;
	if (mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_PORT_SET, &idle_ports) != KERN_SUCCESS) {
		abort();
	}
	timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, queue);
	dispatch_source_set_event_handler(timer, ^{ step(); });
	dispatch_activate(timer);
	listen_at(own_port, ^{ asked(); });
	listen_at(idle_ports, ^{ message_waits(); });
}
