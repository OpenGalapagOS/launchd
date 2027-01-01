/* SPDX-License-Identifier: Apache-2.0 */
/* A service: what its description says, and when it is to run. Nothing here asks the kernel for anything, so that
 * the rules can be tried without one. system.c does what this decides. */
#pragma once
#include <mach/mach.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>
#include <xpc/private.h>

/* Seconds that go on while the computer sleeps, from any start. */
typedef double seconds;
#define NEVER 1e300

/* A name that others know the service by. */
struct name {
	char *name;
	mach_port_t port;
	bool is_taken; /* The service receives at it, and launchd does not. */
};
/* One line of StartCalendarInterval. -1 stands for any. */
struct calendar {
	int minute, hour, day, weekday, month;
};
/* What KeepAlive says of a way to end. */
enum keep { NOT_SAID, KEEP, LET_GO };

struct service {
	struct service *next;

	/* What the description says. */
	char *label, *program;
	char **arguments, **environment; /* each ends with NULL */
	char *directory, *root, *user, *group;
	char *streams[3];
	int umask, nice; /* -1 and 0 where nothing is said */
	bool begins_at_once, is_disabled, keeps_alive, leaves_others, runs_only_once;
	enum keep after_success, after_failure, after_crash;
	unsigned throttle, exit_timeout, interval;
	struct calendar *calendar;
	size_t calendar_count;
	struct name *names;
	size_t names_count;
	char *ignored; /* the keys that say nothing here, for people */

	/* What is going on. */
	pid_t process; /* 0 while it does not run */
	int status;    /* how it ended last, as wait(2) says it */
	unsigned runs;
	bool is_wanted, is_stopped, is_removed, was_killed;
	seconds began, ends_by, next_interval;
	time_t next_moment; /* of the calendar, or 0 */
};

enum action { NOTHING, START, END, KILL, FORGET };

/* NULL, with the reason in *why, for what is no description of a service. The reason is not to be freed. */
struct service *service_create(xpc_object_t description, const char **why);
void service_free(struct service *service);

/* It is known from now on. */
void service_loaded(struct service *service, seconds now);
/* Somebody needs it: a message waits for it, or a person asked. */
void service_wanted(struct service *service);
/* It is to end, and not to begin again until it is wanted. */
void service_stop(struct service *service, seconds now);
/* It is to end and to be forgotten. */
void service_remove(struct service *service, seconds now);

/* What is to be done now, which the caller does and then says. *when is the time to ask again, if nothing happens
 * before. */
enum action service_next(struct service *service, seconds now, seconds *when);
void service_began(struct service *service, pid_t process, seconds now);
/* It could not be started. */
void service_failed(struct service *service, seconds now);
void service_ended(struct service *service, int status, seconds now);

/* The next time that a line of a calendar names, after `now`. 0 if there is none within eight years. */
time_t calendar_next(const struct calendar *calendar, time_t now);
