// SPDX-License-Identifier: Apache-2.0
// Starts a service as a process, and sends it signals.
#include "process.h"
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <spawn_private.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#define MOST_GROUPS 16

// What a service has in its environment: what its description says, and where that says nothing, this.
static char **environment_of(const struct service *service, const struct passwd *user)
{
	char name[1024], home[1024 + 8], login[256 + 8];
	const char *ours[] = {"PATH=/usr/bin:/bin:/usr/sbin:/sbin", name, home, login};
	size_t count = 0, made = 0, more = user != NULL ? 4 : 2;

	snprintf(name, sizeof(name), "XPC_SERVICE_NAME=%s", service->label);
	if (user != NULL) {
		snprintf(home, sizeof(home), "HOME=%s", user->pw_dir);
		snprintf(login, sizeof(login), "USER=%s", user->pw_name);
	}
	while (service->environment != NULL && service->environment[count] != NULL) {
		count++;
	}
	char **all = calloc(count + more + 1, sizeof(char *));
	for (; all != NULL && made < count; made++) {
		all[made] = strdup(service->environment[made]);
	}
	for (size_t at = 0; all != NULL && at < more; at++) {
		size_t length = (size_t)(strchr(ours[at], '=') - ours[at]) + 1;
		bool is_said = false;
		for (size_t one = 0; one < count; one++) {
			is_said |= !strncmp(service->environment[one], ours[at], length);
		}
		if (!is_said) {
			all[made++] = strdup(ours[at]);
		}
	}
	return all;
}

// Who it runs as. Only the one who may be anybody can start it as somebody else.
static int run_as(const struct service *service, posix_spawnattr_t *how, const struct passwd *user)
{
	gid_t group = user != NULL ? user->pw_gid : getgid();
	uid_t is = user != NULL ? user->pw_uid : geteuid();
	int groups[MOST_GROUPS], count = MOST_GROUPS;

	if (service->group != NULL) {
		const struct group *named = getgrnam(service->group);
		if (named == NULL) {
			return ESRCH;
		}
		group = named->gr_gid;
	}
	if (is == geteuid() && group == getegid()) {
		return 0;
	}
	if (geteuid() != 0) {
		return EPERM;
	}
	if (user != NULL) {
		getgrouplist(user->pw_name, (int)group, groups, &count);
		count = count < MOST_GROUPS ? count : MOST_GROUPS;
		int error = posix_spawnattr_set_groups_np(how, count, (gid_t *)groups, is);
		if (error != 0) {
			return error;
		}
	}
	int error = posix_spawnattr_set_gid_np(how, group);
	return error != 0 ? error : posix_spawnattr_set_uid_np(how, is);
}

pid_t process_start(struct service *service, mach_port_t bootstrap, int *error)
{
	static const char *const nothing = "/dev/null";
	const struct passwd *user = NULL;
	posix_spawn_file_actions_t files;
	posix_spawnattr_t how;
	sigset_t all, none;
	pid_t process = 0;

	if (service->user != NULL && (user = getpwnam(service->user)) == NULL) {
		*error = ESRCH;
		return 0;
	}
	posix_spawn_file_actions_init(&files);
	posix_spawnattr_init(&how);
	for (int at = 0; at < 3; at++) {
		const char *path = service->streams[at] != NULL ? service->streams[at] : nothing;
		posix_spawn_file_actions_addopen(&files, at, path,
		    at == 0 ? O_RDONLY | O_CREAT : O_WRONLY | O_CREAT | O_APPEND, 0666);
	}
	if (service->directory != NULL) {
		posix_spawn_file_actions_addchdir_np(&files, service->directory);
	}
	sigfillset(&all);
	sigemptyset(&none);
	posix_spawnattr_setsigdefault(&how, &all);
	posix_spawnattr_setsigmask(&how, &none);
	// A group of its own, so that what it starts can be ended with it, and no file of launchd's.
	posix_spawnattr_setpgroup(&how, 0);
	posix_spawnattr_setflags(&how, POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETPGROUP |
	        POSIX_SPAWN_CLOEXEC_DEFAULT);
	*error = posix_spawnattr_setspecialport_np(&how, bootstrap, TASK_BOOTSTRAP_PORT);
	if (*error == 0) {
		*error = run_as(service, &how, user);
	}
	if (*error == 0) {
		char **environment = environment_of(service, user);
		// The mask goes from parent to child, and launchd makes no file of its own meanwhile.
		mode_t mask = umask(service->umask != -1 ? (mode_t)service->umask : 022);
		*error = environment == NULL ? ENOMEM
		    : strchr(service->program, '/') != NULL
		    ? posix_spawn(&process, service->program, &files, &how, service->arguments, environment)
		    : posix_spawnp(&process, service->program, &files, &how, service->arguments, environment);
		umask(mask);
		for (char **one = environment; one != NULL && *one != NULL; one++) {
			free(*one);
		}
		free(environment);
	}
	posix_spawn_file_actions_destroy(&files);
	posix_spawnattr_destroy(&how);
	if (*error != 0) {
		return 0;
	}
	if (service->nice != 0) {
		setpriority(PRIO_PROCESS, (id_t)process, service->nice);
	}
	return process;
}

void process_signal(pid_t process, int number, bool to_group)
{
	kill(to_group ? -process : process, number);
}
