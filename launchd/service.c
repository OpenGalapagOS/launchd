// SPDX-License-Identifier: Apache-2.0
// What a launchd.plist says, and the rules for when a service runs. The keys and what they mean are those of the
// manual page launchd.plist(5).
#include "service.h"
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

// Reading. The first thing that is wrong ends it, with the reason in `why`.

struct reading {
	struct service *into;
	const char *why;
};

static void *some(size_t count, size_t size)
{
	void *memory = calloc(count ? count : 1, size);

	if (memory == NULL) {
		abort();
	}
	return memory;
}

static char *copied(const char *text)
{
	return strcpy(some(strlen(text) + 1, 1), text);
}

static char *joined(const char *one, const char *between, const char *other)
{
	char *made = some(strlen(one) + strlen(between) + strlen(other) + 1, 1);

	return strcat(strcat(strcpy(made, one), between), other);
}

static bool is_a(struct reading *reading, xpc_object_t value, xpc_type_t type, const char *why)
{
	if (xpc_get_type(value) != type && reading->why == NULL) {
		reading->why = why;
	}
	return xpc_get_type(value) == type;
}

static void read_text(struct reading *reading, xpc_object_t value, char **into, const char *why)
{
	if (is_a(reading, value, XPC_TYPE_STRING, why)) {
		*into = copied(xpc_string_get_string_ptr(value));
	}
}

static void read_yes(struct reading *reading, xpc_object_t value, bool *into, const char *why)
{
	if (is_a(reading, value, XPC_TYPE_BOOL, why)) {
		*into = xpc_bool_get_value(value);
	}
}

static int64_t read_number(struct reading *reading, xpc_object_t value, int64_t least, int64_t most, const char *why)
{
	int64_t number = least;

	if (is_a(reading, value, XPC_TYPE_INT64, why)) {
		number = xpc_int64_get_value(value);
		if ((number < least || number > most) && reading->why == NULL) {
			reading->why = why;
		}
	}
	return number;
}

static void read_arguments(struct reading *reading, xpc_object_t value)
{
	static const char why[] = "ProgramArguments is not an array of strings";

	if (!is_a(reading, value, XPC_TYPE_ARRAY, why)) {
		return;
	}
	size_t count = xpc_array_get_count(value);
	reading->into->arguments = some(count + 1, sizeof(char *));
	for (size_t at = 0; at < count && reading->why == NULL; at++) {
		read_text(reading, xpc_array_get_value(value, at), &reading->into->arguments[at], why);
	}
}

static void read_environment(struct reading *reading, xpc_object_t value)
{
	static const char why[] = "EnvironmentVariables is not a dictionary of strings";
	__block size_t at = 0;

	if (!is_a(reading, value, XPC_TYPE_DICTIONARY, why)) {
		return;
	}
	char **all = reading->into->environment = some(xpc_dictionary_get_count(value) + 1, sizeof(char *));
	xpc_dictionary_apply(value, ^bool(const char *key, xpc_object_t text) {
		if (is_a(reading, text, XPC_TYPE_STRING, why)) {
			all[at++] = joined(key, "=", xpc_string_get_string_ptr(text));
		}
		return reading->why == NULL;
	});
}

static enum keep kept(struct reading *reading, xpc_object_t value)
{
	bool yes = false;

	read_yes(reading, value, &yes, "KeepAlive has something else than yes or no");
	return yes ? KEEP : LET_GO;
}

static void ignore(struct service *service, const char *key)
{
	char *more = service->ignored != NULL ? joined(service->ignored, ", ", key) : copied(key);

	free(service->ignored);
	service->ignored = more;
}

static void read_keep_alive(struct reading *reading, xpc_object_t value)
{
	struct service *service = reading->into;

	if (xpc_get_type(value) == XPC_TYPE_BOOL) {
		service->keeps_alive = xpc_bool_get_value(value);
		service->begins_at_once |= service->keeps_alive;
		return;
	}
	if (!is_a(reading, value, XPC_TYPE_DICTIONARY, "KeepAlive is neither yes or no nor a dictionary")) {
		return;
	}
	xpc_dictionary_apply(value, ^bool(const char *key, xpc_object_t what) {
		if (!strcmp(key, "SuccessfulExit")) {
			// It says for both ways to end: as long as it ends like this, it begins again.
			service->after_success = kept(reading, what);
			service->after_failure = service->after_success == KEEP ? LET_GO : KEEP;
			service->begins_at_once = true;
		} else if (!strcmp(key, "Crashed")) {
			service->after_crash = kept(reading, what);
		} else {
			ignore(service, key);
		}
		return reading->why == NULL;
	});
}

static void read_moment(struct reading *reading, xpc_object_t value, struct calendar *into)
{
	static const char why[] = "StartCalendarInterval has a time that there is not";

	*into = (struct calendar){-1, -1, -1, -1, -1};
	if (!is_a(reading, value, XPC_TYPE_DICTIONARY, "StartCalendarInterval has something else than dictionaries")) {
		return;
	}
	xpc_dictionary_apply(value, ^bool(const char *key, xpc_object_t number) {
		if (!strcmp(key, "Minute")) {
			into->minute = (int)read_number(reading, number, 0, 59, why);
		} else if (!strcmp(key, "Hour")) {
			into->hour = (int)read_number(reading, number, 0, 23, why);
		} else if (!strcmp(key, "Day")) {
			into->day = (int)read_number(reading, number, 1, 31, why);
		} else if (!strcmp(key, "Weekday")) {
			into->weekday = (int)read_number(reading, number, 0, 7, why) % 7; // Sunday is 0 and 7.
		} else if (!strcmp(key, "Month")) {
			into->month = (int)read_number(reading, number, 1, 12, why);
		} else if (reading->why == NULL) {
			reading->why = why;
		}
		return reading->why == NULL;
	});
}

static void read_calendar(struct reading *reading, xpc_object_t value)
{
	bool is_one = xpc_get_type(value) != XPC_TYPE_ARRAY;
	size_t count = is_one ? 1 : xpc_array_get_count(value);

	reading->into->calendar = some(count, sizeof(struct calendar));
	reading->into->calendar_count = count;
	for (size_t at = 0; at < count; at++) {
		read_moment(reading, is_one ? value : xpc_array_get_value(value, at), &reading->into->calendar[at]);
	}
}

static void read_names(struct reading *reading, xpc_object_t value)
{
	struct service *service = reading->into;

	if (!is_a(reading, value, XPC_TYPE_DICTIONARY, "MachServices is not a dictionary")) {
		return;
	}
	service->names = some(xpc_dictionary_get_count(value), sizeof(struct name));
	xpc_dictionary_apply(value, ^bool(const char *key, xpc_object_t how) {
		// A dictionary has more to say of the name, none of which changes who finds it.
		if (xpc_get_type(how) != XPC_TYPE_DICTIONARY) {
			is_a(reading, how, XPC_TYPE_BOOL, "MachServices has something else than yes for a name");
		}
		service->names[service->names_count++].name = copied(key);
		return reading->why == NULL;
	});
}

static void read_key(struct reading *reading, const char *key, xpc_object_t value)
{
	struct service *service = reading->into;
	static const struct {
		const char *key;
		size_t place;
	} texts[] = {
	    {"Label", offsetof(struct service, label)},
	    {"Program", offsetof(struct service, program)},
	    {"WorkingDirectory", offsetof(struct service, directory)},
	    {"RootDirectory", offsetof(struct service, root)},
	    {"UserName", offsetof(struct service, user)},
	    {"GroupName", offsetof(struct service, group)},
	    {"StandardInPath", offsetof(struct service, streams[0])},
	    {"StandardOutPath", offsetof(struct service, streams[1])},
	    {"StandardErrorPath", offsetof(struct service, streams[2])},
	}, answers[] = {
	    {"RunAtLoad", offsetof(struct service, begins_at_once)},
	    {"Disabled", offsetof(struct service, is_disabled)},
	    {"AbandonProcessGroup", offsetof(struct service, leaves_others)},
	    {"LaunchOnlyOnce", offsetof(struct service, runs_only_once)},
	}, numbers[] = {
	    {"ThrottleInterval", offsetof(struct service, throttle)},
	    {"ExitTimeOut", offsetof(struct service, exit_timeout)},
	    {"StartInterval", offsetof(struct service, interval)},
	};

	for (size_t at = 0; at < sizeof(texts) / sizeof(texts[0]); at++) {
		if (!strcmp(key, texts[at].key)) {
			read_text(reading, value, (char **)((char *)service + texts[at].place), "a key that has a text has none");
			return;
		}
	}
	for (size_t at = 0; at < sizeof(answers) / sizeof(answers[0]); at++) {
		if (!strcmp(key, answers[at].key)) {
			bool yes = false;
			read_yes(reading, value, &yes, "a key that has yes or no has something else");
			// KeepAlive may have said that it begins at once.
			*(bool *)((char *)service + answers[at].place) |= yes;
			return;
		}
	}
	for (size_t at = 0; at < sizeof(numbers) / sizeof(numbers[0]); at++) {
		if (!strcmp(key, numbers[at].key)) {
			*(unsigned *)((char *)service + numbers[at].place) =
			    (unsigned)read_number(reading, value, 0, INT32_MAX, "a number of seconds is none");
			return;
		}
	}
	if (!strcmp(key, "ProgramArguments")) {
		read_arguments(reading, value);
	} else if (!strcmp(key, "EnvironmentVariables")) {
		read_environment(reading, value);
	} else if (!strcmp(key, "KeepAlive")) {
		read_keep_alive(reading, value);
	} else if (!strcmp(key, "StartCalendarInterval")) {
		read_calendar(reading, value);
	} else if (!strcmp(key, "MachServices")) {
		read_names(reading, value);
	} else if (!strcmp(key, "Nice")) {
		service->nice = (int)read_number(reading, value, -20, 20, "Nice is not from -20 to 20");
	} else if (!strcmp(key, "Umask")) {
		// A property list has no numbers to the base of 8, so that a text may have them.
		if (xpc_get_type(value) == XPC_TYPE_STRING) {
			char *end;
			const char *text = xpc_string_get_string_ptr(value);
			long number = strtol(text, &end, 8);
			if (*end != '\0' || end == text || number < 0 || number > 0777) {
				reading->why = "Umask is no mask of files";
			}
			service->umask = (int)number;
		} else {
			service->umask = (int)read_number(reading, value, 0, 0777, "Umask is no mask of files");
		}
	} else {
		ignore(service, key);
	}
}

static void free_all(char **texts)
{
	for (char **one = texts; one != NULL && *one != NULL; one++) {
		free(*one);
	}
	free(texts);
}

void service_free(struct service *service)
{
	char *const texts[] = {service->label, service->program, service->directory, service->root, service->user,
	    service->group, service->streams[0], service->streams[1], service->streams[2], service->ignored};

	for (size_t at = 0; at < sizeof(texts) / sizeof(texts[0]); at++) {
		free(texts[at]);
	}
	free_all(service->arguments);
	free_all(service->environment);
	for (size_t at = 0; at < service->names_count; at++) {
		free(service->names[at].name);
	}
	free(service->names);
	free(service->calendar);
	free(service);
}

struct service *service_create(xpc_object_t description, const char **why)
{
	struct service *service = some(1, sizeof(*service));
	__block struct reading reading = {service, NULL};

	service->umask = -1;
	service->throttle = 10;
	service->exit_timeout = 20;
	service->next_interval = NEVER;
	service->began = -NEVER;
	if (is_a(&reading, description, XPC_TYPE_DICTIONARY, "the description is not a dictionary")) {
		xpc_dictionary_apply(description, ^bool(const char *key, xpc_object_t value) {
			read_key(&reading, key, value);
			return reading.why == NULL;
		});
	}
	if (reading.why == NULL && (service->label == NULL || service->label[0] == '\0')) {
		reading.why = "there is no Label";
	}
	if (reading.why == NULL && service->program == NULL) {
		if (service->arguments == NULL || service->arguments[0] == NULL) {
			reading.why = "there is no Program";
		} else {
			service->program = copied(service->arguments[0]);
		}
	}
	if (reading.why != NULL) {
		*why = reading.why;
		service_free(service);
		return NULL;
	}
	if (service->arguments == NULL || service->arguments[0] == NULL) {
		free(service->arguments);
		service->arguments = some(2, sizeof(char *));
		service->arguments[0] = copied(service->program);
	}
	*why = NULL;
	return service;
}

// The calendar.

static bool names_day(const struct calendar *calendar, const struct tm *day)
{
	if (calendar->month != -1 && calendar->month != day->tm_mon + 1) {
		return false;
	}
	bool is_day = calendar->day == day->tm_mday, is_weekday = calendar->weekday == day->tm_wday;
	if (calendar->day != -1 && calendar->weekday != -1) {
		return is_day || is_weekday; // Either will do when both are said.
	}
	return (calendar->day == -1 || is_day) && (calendar->weekday == -1 || is_weekday);
}

time_t calendar_next(const struct calendar *calendar, time_t now)
{
	struct tm day;

	localtime_r(&now, &day);
	for (int days = 0; days < 8 * 366; days++) {
		// At noon, which every day has: some have no hour at midnight.
		struct tm noon = {.tm_year = day.tm_year, .tm_mon = day.tm_mon, .tm_mday = day.tm_mday + days, .tm_hour = 12,
		    .tm_isdst = -1};
		mktime(&noon);
		if (!names_day(calendar, &noon)) {
			continue;
		}
		int first = calendar->hour == -1 ? 0 : calendar->hour, last = calendar->hour == -1 ? 23 : calendar->hour;
		for (int hour = first; hour <= last; hour++) {
			int from = calendar->minute == -1 ? 0 : calendar->minute, to = calendar->minute == -1 ? 59 : from;
			for (int minute = from; minute <= to; minute++) {
				struct tm moment = {.tm_year = noon.tm_year, .tm_mon = noon.tm_mon, .tm_mday = noon.tm_mday,
				    .tm_hour = hour, .tm_min = minute, .tm_isdst = -1};
				time_t is = mktime(&moment);
				if (is > now) {
					return is;
				}
			}
		}
	}
	return 0;
}

// The rules.

void service_loaded(struct service *service, seconds now)
{
	service->is_wanted = service->begins_at_once && !service->is_disabled;
	service->next_interval = service->interval != 0 ? now + service->interval : NEVER;
}

void service_wanted(struct service *service)
{
	service->is_wanted = true;
	service->is_stopped = false;
}

static void end(struct service *service, seconds now)
{
	service->is_wanted = false;
	service->is_stopped = true;
	// So that the signal goes out at once.
	if (service->process != 0 && service->ends_by == 0) {
		service->ends_by = -NEVER;
	}
}

void service_stop(struct service *service, seconds now) { end(service, now); }

void service_remove(struct service *service, seconds now)
{
	service->is_removed = true;
	end(service, now);
}

enum action service_next(struct service *service, seconds now, seconds *when)
{
	*when = NEVER;
	if (service->process != 0) {
		if (service->ends_by == -NEVER) {
			service->ends_by = service->exit_timeout != 0 ? now + service->exit_timeout : NEVER;
			service->was_killed = false;
			*when = service->ends_by;
			return END;
		}
		if (service->ends_by != 0 && !service->was_killed) {
			if (service->ends_by <= now) {
				service->was_killed = true;
				return KILL;
			}
			*when = service->ends_by;
		}
		return NOTHING;
	}
	if (service->is_removed) {
		return FORGET;
	}
	if (service->is_disabled || (service->runs_only_once && service->runs != 0)) {
		return NOTHING;
	}
	if (service->next_interval <= now) {
		// The times that went by while the computer slept are one.
		service->next_interval = now + service->interval;
		service->is_wanted = true;
	}
	*when = service->next_interval;
	if (!service->is_wanted) {
		return NOTHING;
	}
	seconds soonest = service->began + service->throttle;
	if (soonest > now) {
		*when = soonest < *when ? soonest : *when;
		return NOTHING;
	}
	return START;
}

void service_began(struct service *service, pid_t process, seconds now)
{
	service->process = process;
	service->began = now;
	service->ends_by = 0;
	service->is_wanted = false;
	service->runs++;
}

void service_failed(struct service *service, seconds now)
{
	service->began = now;
	// A program that is not there will not be there in ten seconds either, if nobody insists.
	service->is_wanted = service->keeps_alive;
}

void service_ended(struct service *service, int status, seconds now)
{
	bool crashed = WIFSIGNALED(status) && WTERMSIG(status) != SIGTERM && WTERMSIG(status) != SIGKILL &&
	    WTERMSIG(status) != SIGINT && WTERMSIG(status) != SIGHUP;
	bool succeeded = WIFEXITED(status) && WEXITSTATUS(status) == 0;

	service->process = 0;
	service->ends_by = 0;
	service->status = status;
	for (size_t at = 0; at < service->names_count; at++) {
		service->names[at].is_taken = false;
	}
	if (service->is_stopped) {
		return;
	}
	enum keep said = succeeded ? service->after_success : service->after_failure;
	if (crashed && service->after_crash != NOT_SAID) {
		said = service->after_crash;
	}
	service->is_wanted |= service->keeps_alive || said == KEEP;
}
