// SPDX-License-Identifier: Apache-2.0
// launchd with its services in one program: a message makes a service begin, the port goes to it and comes back, and
// who asks is answered. Starting a process is what the test does instead, and it is the process.
#include "../../launchd/service.c"
#include "../../launchd/system.c"
#include <bench.h>

static dispatch_queue_t main_queue;
static int starts, signals, last_signal;
static dispatch_semaphore_t started;
static pid_t its_process;

static pid_t start_here(struct service *service, mach_port_t bootstrap, int *error)
{
	CHECK(bootstrap == bootstrap_port);
	if (!strcmp(service->program, "/none")) {
		*error = ENOENT;
		return 0;
	}
	starts++;
	dispatch_semaphore_signal(started);
	return its_process = strcmp(service->label, "other") ? getpid() : 4711;
}

static void signal_here(pid_t process, int number, bool to_group)
{
	if (!to_group) {
		signals++;
		last_signal = number;
	}
}

static void wait_for(dispatch_semaphore_t done)
{
	CHECK(dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) == 0);
}

static xpc_object_t ask(const char *what, const char *key, const char *value)
{
	xpc_object_t question = xpc_dictionary_create_empty(), answer = NULL;

	xpc_dictionary_set_string(question, "ask", what);
	if (key != NULL) {
		xpc_dictionary_set_string(question, key, value);
	}
	CHECK(xpc_port_ask(bootstrap_port, question, &answer) == KERN_SUCCESS);
	xpc_release(question);
	return answer;
}

static int64_t does(const char *what, const char *label)
{
	xpc_object_t answer = ask(what, "label", label);
	int64_t error = xpc_dictionary_get_int64(answer, "error");

	xpc_release(answer);
	return error;
}

static int64_t load(const char *keys)
{
	char text[1024];
	snprintf(text, sizeof(text), "<dict>%s</dict>", keys);
	xpc_object_t question = xpc_dictionary_create_empty(), answer = NULL;
	xpc_object_t description = xpc_create_from_plist(text, strlen(text));

	xpc_dictionary_set_string(question, "ask", "load");
	xpc_dictionary_set_value(question, "description", description);
	CHECK(xpc_port_ask(bootstrap_port, question, &answer) == KERN_SUCCESS);
	int64_t error = xpc_dictionary_get_int64(answer, "error");
	CHECK((error != 0) == (xpc_dictionary_get_string(answer, "why") != NULL));
	xpc_release(answer);
	xpc_release(question);
	xpc_release(description);
	return error;
}

static int64_t said_of(const char *label, const char *key)
{
	xpc_object_t answer = ask("list", NULL, NULL);
	xpc_object_t all = xpc_dictionary_get_array(answer, "services");
	int64_t is = -1;

	for (size_t at = 0; at < xpc_array_get_count(all); at++) {
		xpc_object_t one = xpc_array_get_dictionary(all, at);
		if (!strcmp(xpc_dictionary_get_string(one, "label"), label)) {
			is = xpc_dictionary_get_int64(one, key);
		}
	}
	xpc_release(answer);
	return is;
}

static void ends(int status)
{
	dispatch_sync(main_queue, ^{ system_ended(its_process, status); });
}

// What the service does when it runs: it checks in, and answers once.
static mach_port_t serve(void)
{
	mach_port_t port;
	xpc_object_t message;

	SAME(bootstrap_check_in(bootstrap_port, "org.example.echo", &port), BOOTSTRAP_SUCCESS);
	CHECK(xpc_port_receive(port, &message, NULL) == KERN_SUCCESS);
	xpc_object_t answer = xpc_dictionary_create_reply(message);
	xpc_dictionary_set_int64(answer, "twice", 2 * xpc_dictionary_get_int64(message, "number"));
	CHECK(xpc_port_answer(answer) == KERN_SUCCESS);
	xpc_release(answer);
	xpc_release(message);
	return port;
}

static void send_number(mach_port_t port, int64_t number, dispatch_semaphore_t done)
{
	dispatch_async(dispatch_get_global_queue(0, 0), ^{
		xpc_object_t question = xpc_dictionary_create_empty(), answer = NULL;
		xpc_dictionary_set_int64(question, "number", number);
		CHECK(xpc_port_ask(port, question, &answer) == KERN_SUCCESS);
		SAME(xpc_dictionary_get_int64(answer, "twice"), 2 * number);
		xpc_release(question);
		xpc_release(answer);
		dispatch_semaphore_signal(done);
	});
}

int bench_main(void)
{
	static const struct processes here = {start_here, signal_here};
	dispatch_semaphore_t answered = dispatch_semaphore_create(0);
	mach_port_t port, other;

	started = dispatch_semaphore_create(0);
	main_queue = dispatch_queue_create("launchd", DISPATCH_QUEUE_SERIAL);
	bootstrap_port = new_port();
	dispatch_sync(main_queue, ^{ system_begin(&here, main_queue, bootstrap_port); });

#define ECHO_ "<key>Label</key><string>echo</string><key>Program</key><string>/echo</string><key>ThrottleInterval</key>" \
	"<integer>0</integer><key>MachServices</key><dict><key>org.example.echo</key><true/></dict>"
	SAME(load(ECHO_), 0);
	SAME(load(ECHO_), EINVAL);
	SAME(load("<key>Label</key><string>x</string>"), EINVAL);
	SAME(load("<key>Label</key><string>x</string><key>Program</key><string>/x</string><key>MachServices</key><dict>"
	          "<key>org.example.echo</key><true/></dict>"), EINVAL);
	SAME(said_of("echo", "pid"), 0);

	// Nothing runs until a message is there. The message waits for the service.
	CHECK(bootstrap_look_up(bootstrap_port, "org.example.none", &port) == BOOTSTRAP_UNKNOWN_SERVICE);
	CHECK(bootstrap_look_up(bootstrap_port, "org.example.echo", &port) == BOOTSTRAP_SUCCESS);
	CHECK(bootstrap_check_in(bootstrap_port, "org.example.echo", &other) == BOOTSTRAP_NOT_PRIVILEGED);
	SAME(starts, 0);
	send_number(port, 4, answered);
	wait_for(started);
	mach_port_t its = serve();
	wait_for(answered);
	SAME(said_of("echo", "pid"), getpid());
	CHECK(bootstrap_check_in(bootstrap_port, "org.example.echo", &other) == BOOTSTRAP_SERVICE_ACTIVE);

	// It ends with a message unread. launchd gets the port back, and it begins again for that message.
	send_number(port, 5, answered);
	while (messages_at(its) == 0) {
		usleep(1000);
	}
	mach_port_mod_refs(mach_task_self(), its, MACH_PORT_RIGHT_RECEIVE, -1);
	ends(ENOENT << 8);
	wait_for(started);
	its = serve();
	wait_for(answered);
	SAME(starts, 2);
	mach_port_mod_refs(mach_task_self(), its, MACH_PORT_RIGHT_RECEIVE, -1);
	ends(3 << 8);
	SAME(said_of("echo", "status"), 3 << 8);
	SAME(said_of("echo", "pid"), 0);
	SAME(starts, 2);

	// By hand.
	SAME(does("start", "echo"), 0);
	wait_for(started);
	SAME(does("start", "echo"), 0);
	SAME(starts, 3);
	SAME(does("stop", "echo"), 0);
	CHECK(signals == 1 && last_signal == SIGTERM);
	ends(SIGTERM);
	SAME(does("stop", "none"), ESRCH);
	SAME(does("dance", "echo"), ENOSYS);
	SAME(does("remove", "echo"), 0);
	SAME(said_of("echo", "pid"), -1);
	CHECK(bootstrap_look_up(bootstrap_port, "org.example.echo", &other) == BOOTSTRAP_UNKNOWN_SERVICE);

	// A name that no description has is its program's as long as that keeps the port.
	SAME(bootstrap_check_in(bootstrap_port, "org.example.loose", &its), BOOTSTRAP_SUCCESS);
	SAME(bootstrap_check_in(bootstrap_port, "org.example.loose", &other), BOOTSTRAP_SERVICE_ACTIVE);
	SAME(bootstrap_look_up(bootstrap_port, "org.example.loose", &other), BOOTSTRAP_SUCCESS);
	SAME(other, its);
	mach_port_mod_refs(mach_task_self(), its, MACH_PORT_RIGHT_RECEIVE, -1);
	SAME(bootstrap_look_up(bootstrap_port, "org.example.loose", &other), BOOTSTRAP_UNKNOWN_SERVICE);

	// One that is kept alive, one whose time comes, and one that is not there. Then the end of all.
	SAME(load("<key>Label</key><string>other</string><key>Program</key><string>/other</string><key>KeepAlive</key>"
	          "<true/><key>ThrottleInterval</key><integer>0</integer><key>ExitTimeOut</key><integer>1</integer>"), 0);
	wait_for(started);
	ends(1 << 8);
	wait_for(started);
	SAME(load("<key>Label</key><string>gone</string><key>Program</key><string>/none</string>"
	          "<key>RunAtLoad</key><true/>"), 0);
	SAME(said_of("gone", "status"), ENOENT << 8);
	signals = 0;
	dispatch_sync(main_queue, ^{ system_end(^{ dispatch_semaphore_signal(answered); }); });
	SAME(signals, 1);
	for (int count = 0; count < 300 && signals == 1; count++) {
		usleep(10000);
	}
	CHECK(signals == 2 && last_signal == SIGKILL);
	ends(SIGKILL);
	wait_for(answered);
	SAME(load("<key>Label</key><string>often</string><key>Program</key><string>/often</string><key>StartInterval</key>"
	          "<integer>1</integer>"), 0);
	wait_for(started);
	return bench_wrong;
}
