// SPDX-License-Identifier: Apache-2.0
// The command launchctl against a launchd in the same program, with descriptions from files.
#include "../../launchd/service.c"
#include "../../launchd/system.c"
#include <bench.h>

#define main launchctl
#define asked launchctl_asked
#define list launchctl_list
#define load launchctl_load
#include "../../launchctl/main.c"
#undef main

static pid_t start_here(struct service *service, mach_port_t bootstrap, int *error) { return 4711; }
static void signal_here(pid_t process, int number, bool to_group) {}

static int run(const char *command, const char *one, const char *other)
{
	char *arguments[] = {"launchctl", (char *)command, (char *)one, (char *)other, NULL};

	return launchctl(other != NULL ? 4 : one != NULL ? 3 : 2, arguments);
}

static const char *written(const char *name, const char *text)
{
	static char path[1024];
	size_t length = confstr(_CS_DARWIN_USER_TEMP_DIR, path, sizeof(path));

	if (length == 0 || length > sizeof(path) - 64) {
		strcpy(path, "/tmp/");
	}
	strcat(path, name);
	FILE *file = fopen(path, "w");
	CHECK(file != NULL && fputs(text, file) >= 0 && fclose(file) == 0);
	return path;
}

static pid_t process_of(dispatch_queue_t queue, const char *label)
{
	__block pid_t process = -1;

	dispatch_sync(queue, ^{
		struct service *service = labelled(label);
		process = service != NULL ? service->process : -1;
	});
	return process;
}

int bench_main(void)
{
	static const struct processes here = {start_here, signal_here};
	dispatch_queue_t main_queue = dispatch_queue_create("launchd", DISPATCH_QUEUE_SERIAL);

	// Without launchd it says so, and does nothing.
	bootstrap_port = MACH_PORT_NULL;
	SAME(run("list", NULL, NULL), EXIT_FAILURE);
	bootstrap_port = new_port();
	dispatch_sync(main_queue, ^{ system_begin(&here, main_queue, bootstrap_port); });

	const char *path = written("a.plist", "<plist><dict><key>Label</key><string>org.example.a</string>"
	    "<key>Program</key><string>/bin/a</string></dict></plist>");
	SAME(run("load", "-w", path), EXIT_SUCCESS);
	SAME(run("bootstrap", "system", path), EXIT_FAILURE); // It is there already.
	SAME(process_of(main_queue, "org.example.a"), 0);
	SAME(run("start", "org.example.a", NULL), EXIT_SUCCESS);
	SAME(process_of(main_queue, "org.example.a"), 4711);
	SAME(run("stop", "org.example.a", NULL), EXIT_SUCCESS);
	dispatch_sync(main_queue, ^{ system_ended(4711, 0); });
	SAME(process_of(main_queue, "org.example.a"), 0);
	SAME(run("kickstart", "-k", "system/org.example.a"), EXIT_SUCCESS);
	dispatch_sync(main_queue, ^{ system_ended(4711, 0); });
	SAME(run("list", "org.example.none", NULL), EXIT_FAILURE);
	SAME(run("unload", path, NULL), EXIT_SUCCESS);
	SAME(process_of(main_queue, "org.example.a"), -1);
	SAME(run("remove", "org.example.a", NULL), EXIT_FAILURE);
	SAME(run("load", written("b.plist", "no list"), NULL), EXIT_FAILURE);
	SAME(run("load", "/no/such/file", NULL), EXIT_FAILURE);
	SAME(run("dance", "a", NULL), EX_USAGE);
	SAME(run("load", NULL, NULL), EX_USAGE);
	return bench_wrong;
}
