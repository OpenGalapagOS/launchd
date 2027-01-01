// SPDX-License-Identifier: Apache-2.0
// The files that cfprefsd keeps settings in.
#include "../../cfprefsd/files.c"
#include <bench.h>

static const char FILE_[] = "/private/tmp/one/two/org.example.plist";

static xpc_object_t of(const char *keys)
{
	char text[1024];
	snprintf(text, sizeof(text), "<dict>%s</dict>", keys);
	xpc_object_t made = xpc_create_from_plist(text, strlen(text));
	CHECK(made != NULL);
	return made;
}

static void holds(const char *keys)
{
	int error = -1;
	xpc_object_t wanted = of(keys), is = settings_read(FILE_, &error);
	SAME(error, 0);
	CHECK(is != NULL && xpc_equal(wanted, is));
	xpc_release(wanted);
	xpc_release(is);
}

static mode_t mode_of(const char *file)
{
	struct stat its;
	return stat(file, &its) == 0 ? its.st_mode & 0777 : 0;
}

static void write_text(const char *text)
{
	int opened = open(FILE_, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	SAME(write(opened, text, strlen(text)), strlen(text));
	close(opened);
}

int bench_main(void)
{
	holds(""); // None is no error.
	xpc_object_t changes = of("<key>a</key><integer>1</integer><key>b</key><string>섬</string>");
	SAME(settings_change(FILE_, changes, false), 0);
	holds("<key>a</key><integer>1</integer><key>b</key><string>섬</string>");
	SAME(mode_of(FILE_), 0600);
	SAME(mode_of("/private/tmp/one"), 0700);

	// The rest stays.
	xpc_dictionary_set_value(changes, "a", xpc_null_create());
	xpc_dictionary_set_string(changes, "b", "x");
	xpc_dictionary_set_bool(changes, "c", true);
	SAME(settings_change(FILE_, changes, true), 0);
	holds("<key>b</key><string>x</string><key>c</key><true/>");
	SAME(mode_of(FILE_), 0644);

	// What a property list cannot have changes nothing.
	xpc_dictionary_set_uuid(changes, "u", (uuid_t){1});
	SAME(settings_change(FILE_, changes, true), EINVAL);
	holds("<key>b</key><string>x</string><key>c</key><true/>");
	xpc_dictionary_set_value(changes, "u", NULL);

	// A file somebody wrote as text, and one that is none.
	write_text("<plist><dict><key>z</key><integer>5</integer></dict></plist>");
	holds("<key>z</key><integer>5</integer>");
	write_text("nothing");
	int error;
	CHECK(settings_read(FILE_, &error) == NULL && error == EFTYPE);
	SAME(settings_change(FILE_, changes, false), 0);
	holds("<key>b</key><string>x</string><key>c</key><true/>");
	SAME(access("/private/tmp/one/two/org.example.plist.damaged", F_OK), 0);

	// With the last one gone, the file is too.
	xpc_dictionary_set_value(changes, "b", xpc_null_create());
	xpc_dictionary_set_value(changes, "c", xpc_null_create());
	SAME(settings_change(FILE_, changes, false), 0);
	SAME(access(FILE_, F_OK), -1);
	SAME(settings_change(FILE_, changes, false), 0);
	xpc_release(changes);
	return 0;
}
