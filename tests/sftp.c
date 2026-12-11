/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * tests/sftp.c - unit test of the remote paths ("ssh://host/path": the
 *                POSIX back end's src/host/posix/sftp.c, and the host's
 *                table of files, src/host/os_files.c, which hands them
 *                over); built as test_sftp by `make test`
 *
 * The server is the system's own sftp-server, which is what `ssh -s host
 * sftp` runs on the other side: BGI_SSH names a script that records the
 * arguments it was started with and starts the server in the folder that
 * stands for the user's home.  Without such a server (it is looked for in
 * the usual places) the session groups are skipped.  The groups, in the
 * order they run:
 *
 *   paths    - what is a remote path, and what OS_RemoteAbsolute makes of
 *              one: the scheme, "%xx", doubled and final slashes, an IPv6
 *              address, and what is refused (a host that is an option, a
 *              password, a port that is none) without starting anything
 *   session  - the arguments ssh is started with; stat of a folder, a
 *              file, a link, a missing path, a pipe and the home folder;
 *              a listing (links followed, what is neither left out); a
 *              folder or a file that is not one
 *   files    - reads: a small file, small reads that the read-ahead
 *              serves, one that crosses its end, one at the end of the
 *              file, a large one, and a file of more than a round of
 *              blocks; a session that ended meanwhile is made again and
 *              the file read on
 *   table    - the same through the host's table of files: a stream's
 *              size, position and reads, what cannot be made, written or
 *              removed
 *   failure  - a program that cannot be started, one that ends at once:
 *              nothing is found, and nothing hangs
 */
#include "host/os.h"
#include "host/os_common.h"

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "check.h"

#ifndef BGI_REMOTE

int main(void)
{
	printf("  skipped: this back end has no remote paths\n");
	return 0;
}

#else

#define BIG       300000u
#define LONG_FILE ((9u << 20) + 123u) // more than a round of blocks

// the byte at a place of the test files
static uint8_t Pat(uint64_t i)
{
	return (uint8_t)(i * 7 + i / 251);
}

static void MakeFile(const char* path, uint64_t size, const char* text)
{
	FILE* f = fopen(path, "wb");
	uint64_t i;
	if(!f)
		return;
	if(text)
		fputs(text, f);
	for(i = 0; !text && i < size; i++)
		fputc(Pat(i), f);
	fclose(f);
}

// a folder with everything in it; a link is taken away, not followed
static void RemoveTree(const char* path)
{
	struct stat st;
	DIR* d = lstat(path, &st) == 0 && S_ISDIR(st.st_mode) ? opendir(path) : NULL;
	struct dirent* e;
	if(d)
	{
		while((e = readdir(d)) != NULL)
		{
			char sub[PATH_MAX];
			if(strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
				continue;
			snprintf(sub, sizeof sub, "%s/%s", path, e->d_name);
			RemoveTree(sub);
		}
		closedir(d);
		rmdir(path);
	}
	else
		unlink(path);
}

// the sftp-server of the system; NULL when there is none
static const char* FindServer(void)
{
	static const char* const kPlaces[] = {"/usr/libexec/sftp-server", "/usr/lib/openssh/sftp-server", "/usr/lib/ssh/sftp-server",
		"/usr/libexec/openssh/sftp-server", "/usr/lib/sftp-server", NULL};
	int i;
	for(i = 0; kPlaces[i]; i++)
		if(access(kPlaces[i], X_OK) == 0)
			return kPlaces[i];
	return NULL;
}

// ---- paths --------------------------------------------------------------------------------

static const char* Abs(const char* path, int* ok)
{
	static char out[PATH_MAX];
	*ok = OS_RemoteAbsolute(path, out, sizeof out);
	return out;
}

static void TestPaths(void)
{
	int ok;
	CHECK(OS_RemoteIsPath("ssh://host/p") && OS_RemoteIsPath("SFTP://host/p") && OS_RemoteIsPath("sftp://host"));
	CHECK(!OS_RemoteIsPath("/tmp/ssh://x") && !OS_RemoteIsPath("ssh:/host/p") && !OS_RemoteIsPath("ssh//host/p") && !OS_RemoteIsPath("") && !OS_RemoteIsPath(NULL));

	CHECK(strcmp(Abs("SFTP://User@Host:22/a//b/c/", &ok), "ssh://User@Host:22/a/b/c") == 0 && ok);
	CHECK(strcmp(Abs("ssh://h/a%20b/c%2Fd", &ok), "ssh://h/a b/c/d") == 0 && ok);
	CHECK(strcmp(Abs("ssh://h/100%zz/%4", &ok), "ssh://h/100%zz/%4") == 0 && ok); // (not a code: as it is)
	CHECK(strcmp(Abs("ssh://h", &ok), "ssh://h") == 0 && ok);
	CHECK(strcmp(Abs("ssh://h/", &ok), "ssh://h/") == 0 && ok);
	CHECK(strcmp(Abs("ssh://h/~/g/", &ok), "ssh://h/~/g") == 0 && ok);
	CHECK(strcmp(Abs("ssh://[::1]:2200/x", &ok), "ssh://[::1]:2200/x") == 0 && ok);
	CHECK(strcmp(Abs("ssh://u.v-w_1@h-1.example/x", &ok), "ssh://u.v-w_1@h-1.example/x") == 0 && ok);

	// what is no usable server is handed back as it was
	CHECK(strcmp(Abs("/local/path", &ok), "/local/path") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://-oProxyCommand=x/p", &ok), "ssh://-oProxyCommand=x/p") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://-u@h/p", &ok), "ssh://-u@h/p") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://u:pw@h/p", &ok), "ssh://u:pw@h/p") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://@h/p", &ok), "ssh://@h/p") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://h:99999/p", &ok), "ssh://h:99999/p") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://h:0/p", &ok), "ssh://h:0/p") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://h:/p", &ok), "ssh://h:/p") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://h:2x/p", &ok), "ssh://h:2x/p") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://a b/p", &ok), "ssh://a b/p") == 0 && !ok);
	CHECK(strcmp(Abs("ssh:///p", &ok), "ssh:///p") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://h/a%00b", &ok), "ssh://h/a%00b") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://[::1/p", &ok), "ssh://[::1/p") == 0 && !ok);
	CHECK(strcmp(Abs("ssh://[::g]/p", &ok), "ssh://[::g]/p") == 0 && !ok);
}

// ---- the session --------------------------------------------------------------------------

typedef struct Found
{
	int count;
	char names[16][32];
	int isDir[16];
} Found_t;

static void Collect(void* ctx, const char* name, int isDir)
{
	Found_t* f = (Found_t*)ctx;
	if(f->count < 16)
	{
		snprintf(f->names[f->count], sizeof f->names[0], "%s", name);
		f->isDir[f->count] = isDir;
	}
	f->count++;
}

// 1 when the listing has the name, as a folder (isDir 1) or as a file (0)
static int Has(const Found_t* f, const char* name, int isDir)
{
	int i;
	for(i = 0; i < f->count && i < 16; i++)
		if(strcmp(f->names[i], name) == 0)
			return f->isDir[i] == isDir;
	return 0;
}

static char gRoot[PATH_MAX];      // the scratch folder
static char gBase[PATH_MAX + 64]; // the game folder as a remote path

static void Url(char* out, size_t n, const char* tail)
{
	snprintf(out, n, "%s%s", gBase, tail);
}

static void TestSession(void)
{
	char url[PATH_MAX + 128], args[512] = "", file[PATH_MAX + 32];
	OsNativeStat_t st;
	Found_t found;
	FILE* f;

	Url(url, sizeof url, "");
	CHECK(OS_RemoteStat(url, &st) == OS_NATIVE_DIR);
	snprintf(file, sizeof file, "%s/args.txt", gRoot);
	if((f = fopen(file, "r")) != NULL)
	{
		if(!fgets(args, sizeof args, f))
			args[0] = 0;
		fclose(f);
	}
	CHECK(strncmp(args, "-s -a -x -oClearAllForwardings=yes ", 35) == 0);
	CHECK(strstr(args, " -p 2222 -- tester@localhost sftp") != NULL);

	Url(url, sizeof url, "/big.bin");
	CHECK(OS_RemoteStat(url, &st) == OS_NATIVE_FILE && st.size == BIG && st.mtime > INT64_C(1000000000000));
	Url(url, sizeof url, "/sub");
	CHECK(OS_RemoteStat(url, NULL) == OS_NATIVE_DIR);
	Url(url, sizeof url, "/link"); // a link to a folder
	CHECK(OS_RemoteStat(url, NULL) == OS_NATIVE_DIR);
	Url(url, sizeof url, "/flink"); // and to a file
	CHECK(OS_RemoteStat(url, &st) == OS_NATIVE_FILE && st.size == 5);
	Url(url, sizeof url, "/dangling");
	CHECK(OS_RemoteStat(url, NULL) == OS_NATIVE_NONE);
	Url(url, sizeof url, "/missing");
	CHECK(OS_RemoteStat(url, NULL) == OS_NATIVE_NONE);
	Url(url, sizeof url, "/missing");
	CHECK(OS_RemoteStat(url, NULL) == OS_NATIVE_NONE); // (kept: asked once)
	Url(url, sizeof url, "/fifo");
	CHECK(OS_RemoteStat(url, NULL) == OS_NATIVE_NONE);
	Url(url, sizeof url, "/with space/x.txt");
	CHECK(OS_RemoteStat(url, &st) == OS_NATIVE_FILE && st.size == 1);

	// the home folder: the server's own directory, and below it
	CHECK(OS_RemoteStat("ssh://tester@localhost:2222/~", NULL) == OS_NATIVE_DIR);
	CHECK(OS_RemoteStat("ssh://tester@localhost:2222", NULL) == OS_NATIVE_DIR);
	CHECK(OS_RemoteStat("ssh://tester@localhost:2222/~/game/ipl._bp", &st) == OS_NATIVE_FILE && st.size == 4);
	CHECK(OS_RemoteStat("ssh://tester@localhost:2222/~/game/", NULL) == OS_NATIVE_DIR);
	CHECK(OS_RemoteStat("ssh://tester@localhost:2222/~/nothing", NULL) == OS_NATIVE_NONE);

	// a listing: links followed, a dangling one and a pipe left out
	memset(&found, 0, sizeof found);
	Url(url, sizeof url, "");
	CHECK(OS_RemoteList(url, Collect, &found) == 7 && found.count == 7);
	CHECK(Has(&found, "ipl._bp", 0) && Has(&found, "big.bin", 0) && Has(&found, "huge.bin", 0) && Has(&found, "sub", 1));
	CHECK(Has(&found, "link", 1) && Has(&found, "flink", 0) && Has(&found, "with space", 1));
	CHECK(!Has(&found, "dangling", 0) && !Has(&found, "dangling", 1) && !Has(&found, "fifo", 0));
	CHECK(!Has(&found, ".", 1) && !Has(&found, "..", 1));
	memset(&found, 0, sizeof found);
	Url(url, sizeof url, "/sub");
	CHECK(OS_RemoteList(url, Collect, &found) == 1 && Has(&found, "inner.txt", 0));
	memset(&found, 0, sizeof found);
	Url(url, sizeof url, "/ipl._bp");
	CHECK(OS_RemoteList(url, Collect, &found) == -1 && found.count == 0);
	Url(url, sizeof url, "/missing");
	CHECK(OS_RemoteList(url, Collect, &found) == -1);
	CHECK(OS_RemoteList("ssh://tester@localhost:2222/~/game/sub", Collect, &found) == 1);

	// a file is no folder, a folder is no file
	Url(url, sizeof url, "/sub");
	CHECK(OS_RemoteOpen(url, NULL) == NULL);
	Url(url, sizeof url, "/missing");
	CHECK(OS_RemoteOpen(url, NULL) == NULL);
}

static int Matches(const uint8_t* buf, uint64_t at, size_t n)
{
	size_t i;
	for(i = 0; i < n; i++)
		if(buf[i] != Pat(at + i))
			return 0;
	return 1;
}

static void TestFiles(void)
{
	char url[PATH_MAX + 128];
	uint64_t size = 0;
	OsRemoteFile_t* f;
	uint8_t* buf = (uint8_t*)malloc(LONG_FILE);
	uint8_t small[16];

	Url(url, sizeof url, "/ipl._bp");
	f = OS_RemoteOpen(url, &size);
	CHECK(f != NULL && size == 4);
	if(f)
	{
		CHECK(OS_RemoteRead(f, small, 16) == 4 && memcmp(small, "boot", 4) == 0);
		CHECK(OS_RemoteRead(f, small, 16) == 0);
		CHECK(OS_RemoteSeek(f, 1) && OS_RemoteRead(f, small, 2) == 2 && memcmp(small, "oo", 2) == 0);
		OS_RemoteClose(f);
	}

	Url(url, sizeof url, "/big.bin");
	f = OS_RemoteOpen(url, &size);
	CHECK(f != NULL && size == BIG);
	if(f && buf)
	{
		// small reads: the first fetches ahead, the next ones are served from it
		CHECK(OS_RemoteSeek(f, 1000) && OS_RemoteRead(f, buf, 10) == 10 && Matches(buf, 1000, 10));
		CHECK(OS_RemoteRead(f, buf, 20) == 20 && Matches(buf, 1010, 20));
		CHECK(OS_RemoteSeek(f, 5) && OS_RemoteRead(f, buf, 7) == 7 && Matches(buf, 5, 7)); // (before it)
		// across the end of what was read ahead, and into the next
		CHECK(OS_RemoteSeek(f, 131000) && OS_RemoteRead(f, buf, 5000) == 5000 && Matches(buf, 131000, 5000));
		// one of its own, much larger than the read-ahead, from the middle of it
		CHECK(OS_RemoteSeek(f, 50000) && OS_RemoteRead(f, buf, 200000) == 200000 && Matches(buf, 50000, 200000));
		// the whole file in one call, and the end
		CHECK(OS_RemoteSeek(f, 0) && OS_RemoteRead(f, buf, BIG) == BIG && Matches(buf, 0, BIG));
		CHECK(OS_RemoteRead(f, buf, 10) == 0);
		// across the end of the file: what there is
		CHECK(OS_RemoteSeek(f, BIG - 10) && OS_RemoteRead(f, buf, 100) == 10 && Matches(buf, BIG - 10, 10));
		CHECK(OS_RemoteSeek(f, BIG - 10) && OS_RemoteRead(f, buf, 200000) == 10 && Matches(buf, BIG - 10, 10));
		CHECK(OS_RemoteSeek(f, BIG + 1000) && OS_RemoteRead(f, buf, 10) == 0);
		// the session ends meanwhile: it is made again and the file read on
		CHECK(OS_RemoteSeek(f, 70000) && OS_RemoteRead(f, buf, 100) == 100 && Matches(buf, 70000, 100));
		OS_RemoteShutdown();
		CHECK(OS_RemoteSeek(f, 90000) && OS_RemoteRead(f, buf, 100) == 100 && Matches(buf, 90000, 100));
		OS_RemoteShutdown();
		CHECK(OS_RemoteSeek(f, 0) && OS_RemoteRead(f, buf, 150000) == 150000 && Matches(buf, 0, 150000));
		OS_RemoteClose(f);
	}

	Url(url, sizeof url, "/huge.bin");
	f = OS_RemoteOpen(url, &size);
	CHECK(f != NULL && size == LONG_FILE);
	if(f && buf)
	{
		CHECK(OS_RemoteRead(f, buf, LONG_FILE) == LONG_FILE && Matches(buf, 0, LONG_FILE));
		CHECK(OS_RemoteSeek(f, 8u << 20) && OS_RemoteRead(f, buf, 2u << 20) == LONG_FILE - (8u << 20) && Matches(buf, 8u << 20, LONG_FILE - (8u << 20)));
		OS_RemoteClose(f);
	}
	OS_RemoteClose(NULL);
	free(buf);
}

// ---- the host's table ---------------------------------------------------------------------

static void TestTable(void)
{
	const OpenBGI_Files_t* t = OsCommon_Files();
	char url[PATH_MAX + 128], abs[PATH_MAX + 128];
	OpenBGI_NativeStat_t st;
	Found_t found;
	uint8_t buf[64];
	void* s;

	snprintf(url, sizeof url, "SFTP://tester@localhost:2222%s//", gBase + strlen("ssh://tester@localhost:2222")); // (the scheme, a "//" and a "/" at the end)
	t->nativeAbsolute(NULL, url, abs, sizeof abs);
	CHECK(strcmp(abs, gBase) == 0);
	CHECK(t->nativeStat(NULL, abs, NULL) == OPENBGI_NATIVE_DIR);
	CHECK(t->nativeWritable(NULL, abs) == 0 && t->nativeMkdir(NULL, abs) == 0 && t->nativeRemove(NULL, abs) == 0);

	memset(&found, 0, sizeof found);
	CHECK(t->nativeList(NULL, abs, Collect, &found) == 7 && Has(&found, "sub", 1));

	Url(url, sizeof url, "/big.bin");
	CHECK(t->nativeStat(NULL, url, &st) == OPENBGI_NATIVE_FILE && st.size == BIG);
	s = t->nativeOpen(NULL, url, OPENBGI_OPEN_READ);
	CHECK(s != NULL && t->length(NULL, s) == BIG);
	if(s)
	{
		CHECK(t->read(NULL, s, buf, 64) == 64 && Matches(buf, 0, 64));
		CHECK(t->seek(NULL, s, 1234) && t->read(NULL, s, buf, 64) == 64 && Matches(buf, 1234, 64));
		CHECK(t->read(NULL, s, buf, 64) == 64 && Matches(buf, 1298, 64)); // (it goes on from there)
		CHECK(t->write(NULL, s, buf, 4) == 0);
		CHECK(t->length(NULL, s) == BIG);
		t->close(NULL, s);
	}
	CHECK(t->nativeOpen(NULL, url, OPENBGI_OPEN_CREATE) == NULL);
	Url(url, sizeof url, "/missing");
	CHECK(t->nativeOpen(NULL, url, OPENBGI_OPEN_READ) == NULL);
	Url(url, sizeof url, "/sub");
	CHECK(t->nativeOpen(NULL, url, OPENBGI_OPEN_READ) == NULL);

	// nothing was made on the server by the probe of a folder's being written to
	snprintf(abs, sizeof abs, "%s/home/game/.openbgi-write-test", gRoot);
	CHECK(access(abs, F_OK) != 0);
}

// ---- failures -----------------------------------------------------------------------------

static void TestFailure(void)
{
	Found_t found;
	memset(&found, 0, sizeof found);
	// a program that cannot be started
	setenv("BGI_SSH", "/nonexistent/ssh", 1);
	CHECK(OS_RemoteStat("ssh://nowhere.example/x", NULL) == OS_NATIVE_NONE);
	CHECK(OS_RemoteStat("ssh://nowhere.example/x", NULL) == OS_NATIVE_NONE); // (not tried again)
	CHECK(OS_RemoteList("ssh://nowhere.example/x", Collect, &found) == -1);
	CHECK(OS_RemoteOpen("ssh://nowhere.example/x", NULL) == NULL);
	// one that ends without a session
	setenv("BGI_SSH", "false", 1);
	CHECK(OS_RemoteStat("ssh://ends.example/x", NULL) == OS_NATIVE_NONE);
	CHECK(OS_RemoteList("ssh://ends.example/x", Collect, &found) == -1 && found.count == 0);
}

int main(void)
{
	const char* server = FindServer();
	char script[PATH_MAX + 32], text[PATH_MAX * 3 + 256], path[PATH_MAX + 64], cwd[PATH_MAX];
	FILE* f;

	TestPaths();
	if(!server || !getcwd(cwd, sizeof cwd))
	{
		printf("  skipped: no sftp-server to run the sessions against\n");
		return gFails ? 1 : 0;
	}

	// the scratch tree: a home folder with the game in it, and a script in the place of ssh
	snprintf(gRoot, sizeof gRoot, "%s/bin/test_sftp", cwd);
	RemoveTree(gRoot);
	mkdir("bin", 0777);
	mkdir(gRoot, 0777);
	snprintf(path, sizeof path, "%s/home", gRoot);
	mkdir(path, 0777);
	snprintf(path, sizeof path, "%s/home/game", gRoot);
	mkdir(path, 0777);
	snprintf(path, sizeof path, "%s/home/game/sub", gRoot);
	mkdir(path, 0777);
	snprintf(path, sizeof path, "%s/home/game/with space", gRoot);
	mkdir(path, 0777);
	snprintf(path, sizeof path, "%s/home/game/ipl._bp", gRoot);
	MakeFile(path, 0, "boot");
	snprintf(path, sizeof path, "%s/home/game/big.bin", gRoot);
	MakeFile(path, BIG, NULL);
	snprintf(path, sizeof path, "%s/home/game/huge.bin", gRoot);
	MakeFile(path, LONG_FILE, NULL);
	snprintf(path, sizeof path, "%s/home/game/sub/inner.txt", gRoot);
	MakeFile(path, 0, "inner");
	snprintf(path, sizeof path, "%s/home/game/with space/x.txt", gRoot);
	MakeFile(path, 0, "x");
	snprintf(path, sizeof path, "%s/home/game/link", gRoot);
	symlink("sub", path);
	snprintf(path, sizeof path, "%s/home/game/flink", gRoot);
	symlink("sub/inner.txt", path);
	snprintf(path, sizeof path, "%s/home/game/dangling", gRoot);
	symlink("nothing/here", path);
	snprintf(path, sizeof path, "%s/home/game/fifo", gRoot);
	mkfifo(path, 0600);

	snprintf(script, sizeof script, "%s/fakessh", gRoot);
	snprintf(text, sizeof text, "#!/bin/sh\necho \"$@\" > \"%s/args.txt\"\ncd \"%s/home\" || exit 1\nexec \"%s\"\n", gRoot, gRoot, server);
	f = fopen(script, "w");
	if(f)
	{
		fputs(text, f);
		fclose(f);
	}
	chmod(script, 0755);
	setenv("BGI_SSH", script, 1);
	snprintf(path, sizeof path, "%s/args.txt", gRoot);

	// a refused server starts nothing
	CHECK(OS_RemoteStat("ssh://-oProxyCommand=x/p", NULL) == OS_NATIVE_NONE);
	CHECK(OS_RemoteStat("ssh://u:pw@host/p", NULL) == OS_NATIVE_NONE);
	CHECK(access(path, F_OK) != 0);

	{ // the game folder as the engine would name it: the home folder's real path (the server's own view of it)
		char real[PATH_MAX];
		snprintf(text, sizeof text, "%s/home/game", gRoot);
		if(!realpath(text, real))
			snprintf(real, sizeof real, "%s", text);
		snprintf(gBase, sizeof gBase, "ssh://tester@localhost:2222%s", real);
	}
	TestSession();
	TestFiles();
	TestTable();
	OS_RemoteShutdown();
	TestFailure();
	OS_RemoteShutdown();

	RemoveTree(gRoot);
	if(gFails)
		printf("%d check(s) failed\n", gFails);
	return gFails ? 1 : 0;
}

#endif // BGI_REMOTE
