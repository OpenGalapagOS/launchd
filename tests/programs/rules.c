// SPDX-License-Identifier: Apache-2.0
// What launchd makes of descriptions, and when it starts and ends a service. The time is what the test says.
#include "../../launchd/service.c"
#include <bench.h>

static struct service *of(const char *keys, const char **why)
{
	char text[2048];
	snprintf(text, sizeof(text), "<plist><dict>%s</dict></plist>", keys);
	xpc_object_t list = xpc_create_from_plist(text, strlen(text));
	CHECK(list != NULL);
	struct service *made = service_create(list, why);
	xpc_release(list);
	return made;
}
#define BASE "<key>Label</key><string>a</string><key>Program</key><string>/bin/a</string>"

static struct service *good(const char *keys)
{
	char text[2048];
	const char *why;
	snprintf(text, sizeof(text), BASE "%s", keys);
	struct service *made = of(text, &why);
	if (made == NULL) {
		printf("%s: %s\n", keys, why);
	}
	CHECK(made != NULL);
	return made;
}

// What it says now, and when to ask again.
#define NEXT(what, is_when) \
	do { \
		SAME(service_next(one, now, &when), what); \
		CHECK(when == (is_when)); \
	} while (0)
enum { ENDED_WELL = 0, ENDED_BADLY = 1 << 8, CRASHED = SIGSEGV, TERMINATED = SIGTERM };

static void descriptions(void)
{
	const char *why;
	struct service *one = of("<key>Label</key><string>org.example.a</string><key>ProgramArguments</key><array>"
	    "<string>/bin/a</string><string>-v</string></array><key>EnvironmentVariables</key><dict><key>A</key>"
	    "<string>1</string></dict><key>Umask</key><string>022</string><key>Nice</key><integer>-5</integer>"
	    "<key>StandardOutPath</key><string>/tmp/out</string><key>MachServices</key><dict><key>org.example.a</key><true/>"
	    "<key>org.example.b</key><dict><key>ResetAtClose</key><true/></dict></dict><key>Sockets</key><dict/>"
	    "<key>StartCalendarInterval</key><dict><key>Hour</key><integer>3</integer><key>Weekday</key>"
	    "<integer>7</integer></dict>", &why);
	CHECK(one != NULL && !strcmp(one->label, "org.example.a") && !strcmp(one->program, "/bin/a"));
	CHECK(!strcmp(one->arguments[1], "-v") && one->arguments[2] == NULL);
	CHECK(!strcmp(one->environment[0], "A=1") && one->environment[1] == NULL);
	CHECK(one->umask == 022 && one->nice == -5 && one->throttle == 10 && one->exit_timeout == 20);
	CHECK(!strcmp(one->streams[1], "/tmp/out") && one->streams[0] == NULL);
	CHECK(one->names_count == 2 && !strcmp(one->names[1].name, "org.example.b"));
	CHECK(one->calendar_count == 1 && one->calendar[0].hour == 3 && one->calendar[0].weekday == 0);
	CHECK(one->calendar[0].minute == -1 && !strcmp(one->ignored, "Sockets"));
	service_free(one);
	one = good("");
	CHECK(!strcmp(one->arguments[0], "/bin/a") && one->arguments[1] == NULL && one->umask == -1);
	service_free(one);

	static const char *const wrong[] = {
	    "", "<key>Label</key><string>a</string>", "<key>Program</key><string>/bin/a</string>",
	    "<key>Label</key><integer>1</integer>", "<key>Label</key><string>a</string><key>ProgramArguments</key><array/>",
	    BASE "<key>ProgramArguments</key><array><integer>1</integer></array>",
	    BASE "<key>RunAtLoad</key><string>yes</string>", BASE "<key>StartInterval</key><integer>-1</integer>",
	    BASE "<key>Umask</key><string>9</string>", BASE "<key>KeepAlive</key><string>x</string>",
	    BASE "<key>StartCalendarInterval</key><dict><key>Hour</key><integer>24</integer></dict>",
	    BASE "<key>EnvironmentVariables</key><dict><key>A</key><integer>1</integer></dict>",
	    BASE "<key>MachServices</key><array/>",
	};
	for (size_t at = 0; at < sizeof(wrong) / sizeof(wrong[0]); at++) {
		one = of(wrong[at], &why);
		if (one != NULL) {
			printf("%s is taken\n", wrong[at]);
		}
		CHECK(one == NULL && why != NULL);
	}
}

static void rules(void)
{
	seconds when, now = 1000;
	struct service *one = good("");

	// It waits until somebody wants it, and then again.
	service_loaded(one, now);
	NEXT(NOTHING, NEVER);
	service_wanted(one);
	NEXT(START, NEVER);
	service_began(one, 7, now);
	NEXT(NOTHING, NEVER);
	now += 60;
	service_ended(one, ENDED_WELL, now);
	NEXT(NOTHING, NEVER);
	// Ended by a request, and by force when it does not listen.
	service_wanted(one);
	NEXT(START, NEVER);
	service_began(one, 8, now);
	service_stop(one, now);
	NEXT(END, now + 20);
	NEXT(NOTHING, now + 20);
	now += 20;
	NEXT(KILL, NEVER);
	NEXT(NOTHING, NEVER);
	service_remove(one, now);
	NEXT(NOTHING, NEVER);
	service_ended(one, SIGKILL, now);
	NEXT(FORGET, NEVER);
	service_free(one);

	// It is kept alive, and not more often than every ten seconds.
	one = good("<key>KeepAlive</key><true/>");
	service_loaded(one, now);
	NEXT(START, NEVER);
	service_began(one, 9, now);
	now += 2;
	service_ended(one, CRASHED, now);
	NEXT(NOTHING, now + 8);
	now += 8;
	NEXT(START, NEVER);
	service_failed(one, now);
	NEXT(NOTHING, now + 10);
	now += 10;
	service_began(one, 10, now);
	// Until somebody stops it.
	service_stop(one, now);
	NEXT(END, now + 20);
	service_ended(one, TERMINATED, now);
	now += 100;
	NEXT(NOTHING, NEVER);
	service_free(one);

	// By the way in which it ended.
	static const struct {
		const char *keys;
		int status;
		bool again;
	} ways[] = {
	    {"<key>SuccessfulExit</key><false/>", ENDED_WELL, false},
	    {"<key>SuccessfulExit</key><false/>", ENDED_BADLY, true},
	    {"<key>SuccessfulExit</key><false/>", CRASHED, true},
	    {"<key>SuccessfulExit</key><true/>", ENDED_WELL, true},
	    {"<key>SuccessfulExit</key><true/>", ENDED_BADLY, false},
	    {"<key>Crashed</key><true/>", CRASHED, true},
	    {"<key>Crashed</key><true/>", ENDED_BADLY, false},
	    {"<key>Crashed</key><true/>", TERMINATED, false},
	    {"<key>Crashed</key><false/><key>SuccessfulExit</key><false/>", CRASHED, false},
	};
	for (size_t at = 0; at < sizeof(ways) / sizeof(ways[0]); at++) {
		char keys[256];
		snprintf(keys, sizeof(keys), "<key>KeepAlive</key><dict>%s</dict>", ways[at].keys);
		one = good(keys);
		service_loaded(one, now);
		service_wanted(one);
		service_began(one, 11, now);
		now += 30;
		service_ended(one, ways[at].status, now);
		if ((service_next(one, now, &when) == START) != ways[at].again) {
			printf("%s does not do what it says after %d\n", ways[at].keys, ways[at].status);
			CHECK(0);
		}
		service_free(one);
	}

	// Every minute. While it runs the time goes by, and what the computer slept through is one time.
	one = good("<key>StartInterval</key><integer>60</integer>");
	service_loaded(one, now);
	NEXT(NOTHING, now + 60);
	now += 60;
	NEXT(START, now + 60);
	service_began(one, 12, now);
	now += 500;
	service_ended(one, ENDED_WELL, now);
	NEXT(START, now + 60);
	service_began(one, 13, now);
	service_ended(one, ENDED_WELL, now + 1);
	now += 1;
	NEXT(NOTHING, now + 59);
	service_free(one);

	one = good("<key>RunAtLoad</key><true/><key>LaunchOnlyOnce</key><true/>");
	service_loaded(one, now);
	NEXT(START, NEVER);
	service_began(one, 14, now);
	service_ended(one, ENDED_WELL, now);
	service_wanted(one);
	now += 100;
	NEXT(NOTHING, NEVER);
	service_free(one);
	one = good("<key>RunAtLoad</key><true/><key>Disabled</key><true/>");
	service_loaded(one, now);
	NEXT(NOTHING, NEVER);
	service_free(one);
	// One that is not there is not asked for again and again.
	one = good("<key>RunAtLoad</key><true/>");
	service_loaded(one, now);
	NEXT(START, NEVER);
	service_failed(one, now);
	now += 100;
	NEXT(NOTHING, NEVER);
	service_free(one);
}

static time_t at(int year, int month, int day, int hour, int minute)
{
	struct tm its = {.tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day, .tm_hour = hour, .tm_min = minute,
	    .tm_isdst = -1};
	return mktime(&its);
}

static void calendars(void)
{
	// Any minute, an hour, a day, a weekday, both, a month, a day that few months have, and one that no year has.
	time_t now = at(2027, 1, 1, 14, 30); // a Friday
	SAME(calendar_next(&(struct calendar){-1, -1, -1, -1, -1}, now), at(2027, 1, 1, 14, 31));
	SAME(calendar_next(&(struct calendar){0, 3, -1, -1, -1}, now), at(2027, 1, 2, 3, 0));
	SAME(calendar_next(&(struct calendar){30, 14, -1, -1, -1}, now), at(2027, 1, 2, 14, 30));
	SAME(calendar_next(&(struct calendar){15, -1, -1, -1, -1}, now), at(2027, 1, 1, 15, 15));
	SAME(calendar_next(&(struct calendar){0, 0, -1, 0, -1}, now), at(2027, 1, 3, 0, 0));
	SAME(calendar_next(&(struct calendar){0, 0, 20, 1, -1}, now), at(2027, 1, 4, 0, 0));
	SAME(calendar_next(&(struct calendar){0, 0, 31, -1, -1}, at(2027, 1, 31, 1, 0)), at(2027, 3, 31, 0, 0));
	SAME(calendar_next(&(struct calendar){0, 0, 29, -1, 2}, now), at(2028, 2, 29, 0, 0));
	SAME(calendar_next(&(struct calendar){0, 0, 30, -1, 2}, now), 0);
}

int bench_main(void)
{
	descriptions();
	rules();
	calendars();
	return bench_wrong;
}
