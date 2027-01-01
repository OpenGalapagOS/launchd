// SPDX-License-Identifier: Apache-2.0
// What libxpc does when a program starts, and the names of services, which launchd knows. A program that has no
// launchd finds none.
#include "internal.h"
#include <mach/mach_error.h>
#include <servers/bootstrap.h>
#include <stddef.h>
#include <vproc_priv.h>

void _libxpc_initializer(void)
{
	xpc_begin_classes();
	// launchd gave its port to whoever it started, and they to those they started.
	if (bootstrap_port == MACH_PORT_NULL) {
		task_get_bootstrap_port(mach_task_self(), &bootstrap_port);
	}
}
void xpc_atfork_prepare(void) {}
void xpc_atfork_parent(void) {}
void xpc_atfork_child(void) { xpc_log_forget(); }

// Nothing puts an app into a sandbox here.
bool _xpc_runtime_is_app_sandboxed(void) { return false; }

// Whether launchd started this process is 0, "no", which is what *out holds already.
vproc_err_t vproc_swap_integer(vproc_t vp, vproc_gsk_t key, int64_t *in, int64_t *out)
{
	return (vproc_err_t)vproc_swap_integer;
}

// Asks launchd for the port of a name. The question and the answer are those that launchd knows.
static kern_return_t ask(mach_port_t server, const char *what, const char *name, xpc_object_t *answer)
{
	*answer = NULL;
	if (server == MACH_PORT_NULL) {
		return BOOTSTRAP_UNKNOWN_SERVICE;
	}
	xpc_object_t question = xpc_dictionary_create_empty();
	xpc_dictionary_set_string(question, "ask", what);
	xpc_dictionary_set_string(question, "name", name);
	kern_return_t result = xpc_port_ask(server, question, answer);
	xpc_release(question);
	return result == KERN_SUCCESS ? (kern_return_t)xpc_dictionary_get_int64(*answer, "error") : result;
}

static kern_return_t given(mach_port_t server, const char *what, const char *name,
    mach_port_t (*port_of)(xpc_object_t dictionary, const char *key), mach_port_t *port)
{
	xpc_object_t answer;
	kern_return_t result = ask(server, what, name, &answer);

	*port = result == KERN_SUCCESS ? port_of(answer, "port") : MACH_PORT_NULL;
	if (answer != NULL) {
		xpc_release(answer);
	}
	return result == KERN_SUCCESS && *port == MACH_PORT_NULL ? BOOTSTRAP_UNKNOWN_SERVICE : result;
}

kern_return_t bootstrap_look_up(mach_port_t server, const char *name, mach_port_t *port)
{
	return given(server, "look up", name, xpc_dictionary_copy_mach_send, port);
}

// The flags ask for a name of the system's own launchd, where macOS has one for each user too. Here there is one.
kern_return_t bootstrap_look_up2(mach_port_t server, const char *name, mach_port_t *port, pid_t process, uint64_t flags)
{
	return bootstrap_look_up(server, name, port);
}

kern_return_t bootstrap_check_in(mach_port_t server, const char *name, mach_port_t *port)
{
	return given(server, "check in", name, xpc_dictionary_extract_mach_recv, port);
}

kern_return_t bootstrap_parent(mach_port_t server, mach_port_t *parent)
{
	*parent = MACH_PORT_NULL;
	return BOOTSTRAP_NOT_PRIVILEGED;
}

const char *bootstrap_strerror(kern_return_t result)
{
	switch (result) {
	case BOOTSTRAP_SUCCESS:
		return "success";
	case BOOTSTRAP_NOT_PRIVILEGED:
		return "Permission denied";
	case BOOTSTRAP_UNKNOWN_SERVICE:
		return "Unknown service name";
	default:
		return mach_error_string(result);
	}
}
