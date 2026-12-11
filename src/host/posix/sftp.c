/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * sftp.c - remote paths of the POSIX back end (src/host/os.h: OS_Remote*):
 *          a game, an archive or a patch at "ssh://[user@]host[:port]/path"
 *
 * The files are reached through the system's own ssh program: it is
 * started as `ssh -s host sftp`, and the SFTP protocol (version 3, the one
 * every server speaks) goes over its standard input and output.  So the
 * keys, the agent, ~/.ssh/config, known_hosts and a password prompt on the
 * terminal are the user's own, and no library is added to the program.
 * Nothing is started unless a path with the scheme is used.
 *
 * What a remote path is:
 *
 *   * "ssh://" or "sftp://", an optional "user@", a host (a name, an
 *     address or an IPv6 address in brackets), an optional ":port", and
 *     the path on the server, which begins with '/'.  "/~/dir" is below
 *     the user's home folder, and so is a path that is missing.  The
 *     scheme is taken as lower case "ssh://" from OS_RemoteAbsolute on,
 *     and "%xx" in the path is turned into the byte it stands for
 *     there and nowhere else (the names the engine joins to the path
 *     are not coded);
 *   * read only: nothing is written, made or removed over the connection;
 *   * one session for each user, host and port, kept until the program
 *     ends and started again once when it breaks.  A session that cannot
 *     be made is not tried again.
 *
 * What it keeps: the answers of a listing (kind, size and time of every
 * entry), so that the engine's stat of each file of a folder it just
 * listed costs nothing; and a block of each open file that is read ahead,
 * for the many small reads of an archive's headers.  Large reads are
 * asked for as several requests at a time, so that the speed does not
 * depend on the round trip.  A connection is used by one thread at a
 * time; no callback of the engine runs while it is held.
 *
 * BGI_SSH names another program to start in the place of "ssh", with the
 * same arguments (the tests start the server of the system's own).
 */
#include "posix_internal.h"

#include <ctype.h>
#include <spawn.h>

extern char** environ;

#define SFTP_VERSION     3         // the protocol: draft-ietf-secsh-filexfer-02
#define MAX_PACKET       0x100000u // the longest packet taken from a server
#define BLOCK            0x8000u   // bytes of a read request: every server serves this much
#define WINDOW           16        // read requests asked for before the first answer is waited for
#define ROUND            256       // blocks (8 MB) of a read before it starts over
#define CACHE            0x20000u  // bytes an open file reads ahead
#define MAX_CONNS        8         // hosts at a time
#define MAX_ENTRIES      0x400000u // more entries in a folder than this are taken for an error
#define MAX_CACHED       0x200000u // listed entries kept
#define PATH_BYTES       0x1000    // bytes of a path

// the packets (types) of the protocol
#define FXP_INIT         1
#define FXP_VERSION      2
#define FXP_OPEN         3
#define FXP_CLOSE        4
#define FXP_READ         5
#define FXP_OPENDIR      11
#define FXP_READDIR      12
#define FXP_REALPATH     16
#define FXP_STAT         17
#define FXP_STATUS       101
#define FXP_HANDLE       102
#define FXP_DATA         103
#define FXP_NAME         104
#define FXP_ATTRS        105

#define FX_EOF           1 // the codes of a status that matter
#define FX_NO_SUCH_FILE  2

#define ATTR_SIZE        0x1u // what the attributes of a file hold
#define ATTR_UIDGID      0x2u
#define ATTR_PERMISSIONS 0x4u
#define ATTR_ACMODTIME   0x8u
#define ATTR_EXTENDED    0x80000000u
#define PF_READ          0x1u // open for reading

// the kinds of an entry: the first three are OS_NATIVE_*
#define K_NONE           OS_NATIVE_NONE
#define K_FILE           OS_NATIVE_FILE
#define K_DIR            OS_NATIVE_DIR
#define K_OTHER          3 // a socket, a device, a pipe
#define K_LINK           4 // a symbolic link, as a listing says it
#define K_UNKNOWN        5 // the server did not say

// ---- bytes of a packet -------------------------------------------------------------------------

// a packet being made: the length of its body is put in front when it is sent
typedef struct Out
{
	uint8_t* p;
	size_t len, cap;
	int bad; // memory ran out
} Out_t;

static void OutReserve(Out_t* b, size_t n)
{
	size_t cap;
	uint8_t* p;
	if(b->bad || b->len + n <= b->cap)
		return;
	cap = b->cap ? b->cap : 256;
	while(cap < b->len + n)
		cap *= 2;
	p = (uint8_t*)realloc(b->p, cap);
	if(!p)
	{
		b->bad = 1;
		return;
	}
	b->p = p;
	b->cap = cap;
}

static void OutBytes(Out_t* b, const void* data, size_t n)
{
	OutReserve(b, n);
	if(b->bad)
		return;
	memcpy(b->p + b->len, data, n);
	b->len += n;
}

static void OutU32(Out_t* b, uint32_t v)
{
	uint8_t x[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
	OutBytes(b, x, 4);
}

static void OutU64(Out_t* b, uint64_t v)
{
	OutU32(b, (uint32_t)(v >> 32));
	OutU32(b, (uint32_t)v);
}

static void OutString(Out_t* b, const void* s, size_t n)
{
	OutU32(b, (uint32_t)n);
	OutBytes(b, s, n);
}

// a packet of a type, its length still to come
static void PacketBegin(Out_t* b, uint8_t type)
{
	memset(b, 0, sizeof *b);
	OutU32(b, 0);
	OutBytes(b, &type, 1);
}

// what was received, read from the front; `bad` is set by the first read that finds too little
typedef struct Rd
{
	const uint8_t* p;
	size_t n;
	int bad;
} Rd_t;

static uint32_t RdU32(Rd_t* r)
{
	uint32_t v;
	if(r->n < 4)
	{
		r->bad = 1;
		r->n = 0;
		return 0;
	}
	v = ((uint32_t)r->p[0] << 24) | ((uint32_t)r->p[1] << 16) | ((uint32_t)r->p[2] << 8) | r->p[3];
	r->p += 4;
	r->n -= 4;
	return v;
}

static uint64_t RdU64(Rd_t* r)
{
	uint64_t hi = RdU32(r);
	return (hi << 32) | RdU32(r);
}

// a string of the packet in place (not terminated), its length in *len
static const uint8_t* RdString(Rd_t* r, uint32_t* len)
{
	const uint8_t* s = r->p;
	*len = RdU32(r);
	if(r->bad || *len > r->n)
	{
		r->bad = 1;
		r->n = 0;
		*len = 0;
		return NULL;
	}
	r->p += *len;
	r->n -= *len;
	return s + 4;
}

// ---- remote paths ------------------------------------------------------------------------------

// where a remote path leads: the server, and the path on it
typedef struct Target
{
	char user[128];
	char host[256]; // as written: an IPv6 address has its brackets
	char port[8];
	char path[PATH_BYTES]; // begins with '/', or "" for the home folder
} Target_t;

// the length of the scheme of a remote path ("ssh://" or "sftp://", in any case); 0 for another path
static size_t SchemeLen(const char* s)
{
	if(!s)
		return 0;
	if(strncasecmp(s, "ssh://", 6) == 0)
		return 6;
	if(strncasecmp(s, "sftp://", 7) == 0)
		return 7;
	return 0;
}

int OS_RemoteIsPath(const char* path)
{
	return SchemeLen(path) != 0;
}

static int HexValue(int c)
{
	if(c >= '0' && c <= '9')
		return c - '0';
	if((c | 32) >= 'a' && (c | 32) <= 'f')
		return (c | 32) - 'a' + 10;
	return -1;
}

// a user name ssh takes as it is: no option can be made of it
static int UserOk(const char* s)
{
	if(!*s || *s == '-')
		return 0;
	for(; *s; s++)
		if(!isalnum((unsigned char)*s) && !strchr("._+-", *s))
			return 0;
	return 1;
}

// a host name or address, which no option can be made of either
static int HostOk(const char* s)
{
	size_t len = strlen(s);
	if(len < 1 || *s == '-')
		return 0;
	if(*s == '[')
	{
		if(len < 3 || s[len - 1] != ']')
			return 0;
		for(s++; s[1]; s++)
			if(!isxdigit((unsigned char)*s) && *s != ':' && *s != '.')
				return 0;
		return 1;
	}
	for(; *s; s++)
		if(!isalnum((unsigned char)*s) && !strchr(".-_", *s))
			return 0;
	return 1;
}

// `s` without "//" or a "/" at its end (the root stays "/")
static void PathClean(char* s)
{
	char* w = s;
	const char* r = s;
	while(*r)
	{
		if(*r == '/' && w > s && w[-1] == '/')
		{
			r++;
			continue;
		}
		*w++ = *r++;
	}
	*w = 0;
	while(w - s > 1 && w[-1] == '/')
		*--w = 0;
}

/* The parts of a remote path; `decode` turns "%xx" of the path into bytes
 * (OS_RemoteAbsolute does, the paths made from its answer do not).  0 when
 * it is none, names a password or an unusable user, host or port, or is
 * too long. */
static int ParseUrl(const char* url, int decode, Target_t* t)
{
	size_t skip = SchemeLen(url);
	const char *auth = url + skip, *end, *at = NULL, *p;
	char host[sizeof t->host + 8];
	size_t n, o = 0;
	memset(t, 0, sizeof *t);
	if(!skip)
		return 0;
	end = strchr(auth, '/');
	if(!end)
		end = auth + strlen(auth);
	for(p = auth; p < end; p++)
		if(*p == '@')
			at = p;
	if(at)
	{
		n = (size_t)(at - auth);
		if(n >= sizeof t->user)
			return 0;
		memcpy(t->user, auth, n);
		auth = at + 1;
		if(!UserOk(t->user)) // (a "user:password" is no user)
			return 0;
	}
	n = (size_t)(end - auth);
	if(n >= sizeof host)
		return 0;
	memcpy(host, auth, n);
	host[n] = 0;
	p = host[0] == '[' ? strchr(host, ']') : host + strcspn(host, ":");
	if(!p)
		return 0;
	if(host[0] == '[')
		p++;
	if(*p == ':')
	{
		const char* d;
		if(strlen(p + 1) >= sizeof t->port || !p[1])
			return 0;
		for(d = p + 1; *d; d++)
			if(*d < '0' || *d > '9')
				return 0;
		if(atoi(p + 1) < 1 || atoi(p + 1) > 65535)
			return 0;
		strcpy(t->port, p + 1);
	}
	else if(*p)
		return 0;
	n = (size_t)(p - host);
	if(n >= sizeof t->host)
		return 0;
	memcpy(t->host, host, n);
	t->host[n] = 0;
	if(!HostOk(t->host))
		return 0;
	for(p = end; *p; p++)
	{
		int c = (unsigned char)*p;
		if(decode && c == '%' && HexValue(p[1]) >= 0 && HexValue(p[2]) >= 0)
		{
			c = HexValue(p[1]) * 16 + HexValue(p[2]);
			p += 2;
			if(!c)
				return 0;
		}
		if(o + 1 >= sizeof t->path)
			return 0;
		t->path[o++] = (char)c;
	}
	t->path[o] = 0;
	PathClean(t->path);
	return 1;
}

int OS_RemoteAbsolute(const char* path, char* out, size_t n)
{
	Target_t t;
	if(!ParseUrl(path, 1, &t))
	{
		snprintf(out, n, "%s", path);
		return 0;
	}
	snprintf(out, n, "ssh://%s%s%s%s%s%s", t.user, t.user[0] ? "@" : "", t.host, t.port[0] ? ":" : "", t.port, t.path);
	return 1;
}

// ---- the answers kept --------------------------------------------------------------------------

// what is known of a path on the server
typedef struct Entry
{
	uint8_t kind; // K_*
	uint64_t size;
	int64_t mtime; // milliseconds since 1970
} Entry_t;

// a table of paths: open addressing, grown when half full
typedef struct Slot
{
	char* key; // the absolute path; NULL for a free slot
	Entry_t e;
} Slot_t;

typedef struct Cache
{
	Slot_t* slots;
	size_t cap, count;
} Cache_t;

static size_t CacheHash(const char* s)
{
	size_t h = 14695981039346656037ull;
	while(*s)
		h = (h ^ (unsigned char)*s++) * 1099511628211ull;
	return h;
}

static Slot_t* CacheFind(const Cache_t* c, const char* key)
{
	size_t i;
	if(!c->cap)
		return NULL;
	for(i = CacheHash(key) & (c->cap - 1); c->slots[i].key; i = (i + 1) & (c->cap - 1))
		if(strcmp(c->slots[i].key, key) == 0)
			return &c->slots[i];
	return NULL;
}

static void CachePut(Cache_t* c, const char* key, const Entry_t* e)
{
	Slot_t* s = CacheFind(c, key);
	size_t i;
	if(s)
	{
		s->e = *e;
		return;
	}
	if(c->count >= MAX_CACHED)
		return;
	if((c->count + 1) * 2 > c->cap)
	{
		size_t cap = c->cap ? c->cap * 2 : 256, k;
		Slot_t* grown = (Slot_t*)calloc(cap, sizeof *grown);
		if(!grown)
			return;
		for(k = 0; k < c->cap; k++)
			if(c->slots[k].key)
			{
				for(i = CacheHash(c->slots[k].key) & (cap - 1); grown[i].key; i = (i + 1) & (cap - 1))
					;
				grown[i] = c->slots[k];
			}
		free(c->slots);
		c->slots = grown;
		c->cap = cap;
	}
	for(i = CacheHash(key) & (c->cap - 1); c->slots[i].key; i = (i + 1) & (c->cap - 1))
		;
	c->slots[i].key = (char*)malloc(strlen(key) + 1);
	if(!c->slots[i].key)
		return;
	strcpy(c->slots[i].key, key);
	c->slots[i].e = *e;
	c->count++;
}

// ---- a session ---------------------------------------------------------------------------------

typedef struct Conn
{
	char label[400]; // "user@host" and the port, for the messages
	Target_t at;     // the server (its path is not used)
	pthread_mutex_t lock;
	pid_t pid;
	int in, out;     // the program's standard output, which is read, and its standard input
	int up;          // the session works
	int giveUp;      // it could not be made, or not made again: nothing is tried
	uint32_t gen;    // counts the sessions made, so that a file knows its handle is gone
	uint32_t nextId; // of the requests
	char* home;      // the user's folder on the server, once asked
	Cache_t cache;   // what the listings told
} Conn_t;

static Conn_t gConns[MAX_CONNS];
static int gConnCount;
static pthread_mutex_t gTable = PTHREAD_MUTEX_INITIALIZER; // the table of sessions
static int gAtExit;

// closes the pipes and ends the program that was started
static void Drop(Conn_t* c)
{
	int status;
	if(c->in >= 0)
		close(c->in);
	if(c->out >= 0)
		close(c->out);
	c->in = c->out = -1;
	c->up = 0;
	if(c->pid > 0)
	{
		if(waitpid(c->pid, &status, WNOHANG) == 0)
		{ // it ends when its input does; one that does not is stopped
			kill(c->pid, SIGTERM);
			waitpid(c->pid, &status, 0);
		}
		c->pid = 0;
	}
}

static void Shutdown(void)
{
	int i;
	for(i = 0; i < gConnCount; i++)
		Drop(&gConns[i]);
}

void OS_RemoteShutdown(void)
{
	Shutdown();
}

// a pipe whose ends are above the standard streams and closed by an exec
static int MakePipe(int fds[2])
{
	int i;
	if(pipe(fds) != 0)
		return 0;
	for(i = 0; i < 2; i++)
	{
#ifdef F_DUPFD_CLOEXEC
		int moved = fcntl(fds[i], F_DUPFD_CLOEXEC, 3);
#else
		int moved = fcntl(fds[i], F_DUPFD, 3);
		if(moved >= 0)
			fcntl(moved, F_SETFD, FD_CLOEXEC);
#endif
		close(fds[i]);
		fds[i] = moved;
	}
	if(fds[0] < 0 || fds[1] < 0)
	{
		if(fds[0] >= 0)
			close(fds[0]);
		if(fds[1] >= 0)
			close(fds[1]);
		return 0;
	}
	return 1;
}

/* Starts `ssh -s host sftp` with its standard input and output on pipes
 * (its standard error stays the terminal's: it asks there for a password or
 * a host key, and says why it failed).  Its SIGPIPE is the default again. */
static int Spawn(Conn_t* c)
{
	const char* prog = getenv("BGI_SSH");
	char target[sizeof c->at.user + sizeof c->at.host + 2], host[sizeof c->at.host];
	const char* argv[16];
	int n = 0, toChild[2], fromChild[2], r;
	posix_spawn_file_actions_t fa;
	posix_spawnattr_t attr;
	sigset_t defaults;
	size_t hlen = strlen(c->at.host);
	if(!prog || !*prog)
		prog = "ssh";
	if(hlen > 1 && c->at.host[0] == '[')
	{ // ssh wants an IPv6 address without its brackets
		memcpy(host, c->at.host + 1, hlen - 2);
		host[hlen - 2] = 0;
	}
	else
		snprintf(host, sizeof host, "%s", c->at.host);
	snprintf(target, sizeof target, "%s%s%s", c->at.user, c->at.user[0] ? "@" : "", host);
	argv[n++] = prog;
	argv[n++] = "-s";
	argv[n++] = "-a";
	argv[n++] = "-x";
	argv[n++] = "-oClearAllForwardings=yes";
	argv[n++] = "-oConnectTimeout=20";
	argv[n++] = "-oServerAliveInterval=15";
	argv[n++] = "-oServerAliveCountMax=4";
	if(c->at.port[0])
	{
		argv[n++] = "-p";
		argv[n++] = c->at.port;
	}
	argv[n++] = "--";
	argv[n++] = target;
	argv[n++] = "sftp";
	argv[n] = NULL;
	signal(SIGPIPE, SIG_IGN); // a session that ends is an error of the write, not the end of the program
	if(!MakePipe(toChild))
		return 0;
	if(!MakePipe(fromChild))
	{
		close(toChild[0]);
		close(toChild[1]);
		return 0;
	}
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_adddup2(&fa, toChild[0], 0);
	posix_spawn_file_actions_adddup2(&fa, fromChild[1], 1);
	posix_spawnattr_init(&attr);
	sigemptyset(&defaults);
	sigaddset(&defaults, SIGPIPE);
	posix_spawnattr_setsigdefault(&attr, &defaults);
	posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGDEF);
	r = posix_spawnp(&c->pid, prog, &fa, &attr, (char* const*)argv, environ);
	posix_spawn_file_actions_destroy(&fa);
	posix_spawnattr_destroy(&attr);
	close(toChild[0]);
	close(fromChild[1]);
	if(r != 0)
	{
		close(toChild[1]);
		close(fromChild[0]);
		c->pid = 0;
		errno = r;
		return 0;
	}
	c->out = toChild[1];
	c->in = fromChild[0];
	return 1;
}

// ---- packets over the pipes --------------------------------------------------------------------

// sends a packet and frees it; a write that fails ends the session
static int Send(Conn_t* c, Out_t* b)
{
	size_t done = 0, body = b->len - 4;
	int ok = !b->bad && c->up;
	if(ok)
	{
		b->p[0] = (uint8_t)(body >> 24);
		b->p[1] = (uint8_t)(body >> 16);
		b->p[2] = (uint8_t)(body >> 8);
		b->p[3] = (uint8_t)body;
	}
	while(ok && done < b->len)
	{
		ssize_t w = write(c->out, b->p + done, b->len - done);
		if(w < 0 && errno == EINTR)
			continue;
		if(w <= 0)
		{
			Drop(c);
			ok = 0;
			break;
		}
		done += (size_t)w;
	}
	free(b->p);
	b->p = NULL;
	return ok;
}

static int ReadFull(int fd, void* buf, size_t n)
{
	uint8_t* p = (uint8_t*)buf;
	while(n)
	{
		ssize_t r = read(fd, p, n);
		if(r < 0 && errno == EINTR)
			continue;
		if(r <= 0)
			return 0;
		p += r;
		n -= (size_t)r;
	}
	return 1;
}

// a packet received: its type, and the rest of it
typedef struct Resp
{
	uint8_t type;
	uint8_t* raw;
	const uint8_t* p;
	size_t n;
} Resp_t;

static void RespFree(Resp_t* r)
{
	free(r->raw);
	r->raw = NULL;
}

// the next packet; a session that is cut or speaks nonsense ends
static int Recv(Conn_t* c, Resp_t* r)
{
	uint8_t head[4];
	uint32_t len;
	memset(r, 0, sizeof *r);
	if(!c->up || !ReadFull(c->in, head, 4))
	{
		Drop(c);
		return 0;
	}
	len = ((uint32_t)head[0] << 24) | ((uint32_t)head[1] << 16) | ((uint32_t)head[2] << 8) | head[3];
	if(len < 1 || len > MAX_PACKET || !(r->raw = (uint8_t*)malloc(len)) || !ReadFull(c->in, r->raw, len))
	{
		RespFree(r);
		Drop(c);
		return 0;
	}
	r->type = r->raw[0];
	r->p = r->raw + 1;
	r->n = len - 1;
	return 1;
}

/* The next answer to a request of the ids from `first` on, `count` of
 * them (an answer to an earlier one, whose request was given up, is let
 * go); the packet is left after its id, which is in *id. */
static int RecvAnswer(Conn_t* c, uint32_t first, uint32_t count, uint32_t* id, Resp_t* r)
{
	for(;;)
	{
		Rd_t rd;
		if(!Recv(c, r))
			return 0;
		rd.p = r->p;
		rd.n = r->n;
		rd.bad = 0;
		*id = RdU32(&rd);
		if(!rd.bad && *id - first < count)
		{
			r->p = rd.p;
			r->n = rd.n;
			return 1;
		}
		RespFree(r);
	}
}

// a request of a type with its id, ready for its arguments
static uint32_t Begin(Conn_t* c, Out_t* b, uint8_t type)
{
	uint32_t id = ++c->nextId;
	PacketBegin(b, type);
	OutU32(b, id);
	return id;
}

// sends the request and waits for its answer
static int Call(Conn_t* c, Out_t* b, uint32_t id, Resp_t* r)
{
	uint32_t got;
	return Send(c, b) && RecvAnswer(c, id, 1, &got, r);
}

// a request whose only argument is a path
static int PathCall(Conn_t* c, uint8_t type, const char* path, Resp_t* r)
{
	Out_t b;
	uint32_t id = Begin(c, &b, type);
	OutString(&b, path, strlen(path));
	return Call(c, &b, id, r);
}

// the code of a status
static uint32_t StatusCode(const Resp_t* r)
{
	Rd_t rd;
	rd.p = r->p;
	rd.n = r->n;
	rd.bad = 0;
	return RdU32(&rd);
}

// ---- the session -------------------------------------------------------------------------------

// starts the protocol: our version, theirs
static int Handshake(Conn_t* c)
{
	Out_t b;
	Resp_t r;
	Rd_t rd;
	int ok;
	PacketBegin(&b, FXP_INIT);
	OutU32(&b, SFTP_VERSION);
	if(!Send(c, &b) || !Recv(c, &r))
		return 0;
	rd.p = r.p;
	rd.n = r.n;
	rd.bad = 0;
	ok = r.type == FXP_VERSION && RdU32(&rd) >= SFTP_VERSION && !rd.bad;
	RespFree(&r);
	return ok;
}

// starts a session; the lock is held.  A message says what failed.
static int Connect(Conn_t* c)
{
	Drop(c);
	if(!Spawn(c))
	{
		const char* prog = getenv("BGI_SSH");
		fprintf(stderr, "openbgi: %s: cannot start %s: %s\n", c->label, prog && *prog ? prog : "ssh", strerror(errno));
		return 0;
	}
	c->up = 1;
	if(!Handshake(c))
	{
		Drop(c);
		fprintf(stderr, "openbgi: %s: no SFTP session (ssh's own message, if any, is above)\n", c->label);
		return 0;
	}
	c->gen++;
	free(c->home);
	c->home = NULL;
	return 1;
}

// the session of a server, made when there is none (its slot in the table); NULL when the table is full
static Conn_t* FindConn(const Target_t* t)
{
	Conn_t* c = NULL;
	int i;
	pthread_mutex_lock(&gTable);
	for(i = 0; i < gConnCount; i++)
		if(strcmp(gConns[i].at.user, t->user) == 0 && strcmp(gConns[i].at.host, t->host) == 0 && strcmp(gConns[i].at.port, t->port) == 0)
			c = &gConns[i];
	if(!c && gConnCount < MAX_CONNS)
	{
		c = &gConns[gConnCount++];
		c->at = *t;
		c->at.path[0] = 0;
		c->in = c->out = -1;
		pthread_mutex_init(&c->lock, NULL);
		snprintf(c->label, sizeof c->label, "ssh://%s%s%s%s%s", t->user, t->user[0] ? "@" : "", t->host, t->port[0] ? ":" : "", t->port);
		if(!gAtExit)
		{
			gAtExit = 1;
			atexit(Shutdown);
		}
	}
	pthread_mutex_unlock(&gTable);
	return c;
}

// takes the session's lock and starts the session if it is down; 0 when it cannot be had (the lock is free then)
static int Hold(Conn_t* c)
{
	pthread_mutex_lock(&c->lock);
	if(!c->up && (c->giveUp || !Connect(c)))
	{
		c->giveUp = 1;
		pthread_mutex_unlock(&c->lock);
		return 0;
	}
	return 1;
}

static void Release(Conn_t* c)
{
	pthread_mutex_unlock(&c->lock);
}

// the session of the target, held
static Conn_t* Acquire(const Target_t* t)
{
	Conn_t* c = FindConn(t);
	return c && Hold(c) ? c : NULL;
}

// ---- what the server says about a path ---------------------------------------------------------

typedef struct Attrs
{
	uint32_t flags, perm, mtime;
	uint64_t size;
} Attrs_t;

static int RdAttrs(Rd_t* r, Attrs_t* a)
{
	memset(a, 0, sizeof *a);
	a->flags = RdU32(r);
	if(a->flags & ATTR_SIZE)
		a->size = RdU64(r);
	if(a->flags & ATTR_UIDGID)
	{
		RdU32(r);
		RdU32(r);
	}
	if(a->flags & ATTR_PERMISSIONS)
		a->perm = RdU32(r);
	if(a->flags & ATTR_ACMODTIME)
	{
		RdU32(r);
		a->mtime = RdU32(r);
	}
	if(a->flags & ATTR_EXTENDED)
	{
		uint32_t n = RdU32(r), i, len;
		for(i = 0; i < n && !r->bad; i++)
		{
			RdString(r, &len);
			RdString(r, &len);
		}
	}
	return !r->bad;
}

static uint8_t KindOf(const Attrs_t* a)
{
	if(!(a->flags & ATTR_PERMISSIONS))
		return K_UNKNOWN;
	switch(a->perm & S_IFMT)
	{
		case S_IFDIR: return K_DIR;
		case S_IFREG: return K_FILE;
		case S_IFLNK: return K_LINK;
		default: return K_OTHER;
	}
}

static Entry_t EntryOf(const Attrs_t* a)
{
	Entry_t e;
	e.kind = KindOf(a);
	e.size = (a->flags & ATTR_SIZE) ? a->size : 0;
	e.mtime = (a->flags & ATTR_ACMODTIME) ? (int64_t)a->mtime * 1000 : 0;
	return e;
}

/* STAT of an absolute path on the server (links followed): a definite
 * answer - what is there, or that nothing is - is kept; a session that
 * fails leaves K_NONE and nothing kept. */
static Entry_t StatRemote(Conn_t* c, const char* path)
{
	Entry_t e;
	Resp_t r;
	memset(&e, 0, sizeof e);
	if(!PathCall(c, FXP_STAT, path, &r))
		return e;
	if(r.type == FXP_ATTRS)
	{
		Rd_t rd;
		Attrs_t a;
		rd.p = r.p;
		rd.n = r.n;
		rd.bad = 0;
		if(RdAttrs(&rd, &a))
		{
			e = EntryOf(&a);
			if(e.kind == K_UNKNOWN || e.kind == K_LINK) // (a server that names no mode: a file)
				e.kind = K_FILE;
			CachePut(&c->cache, path, &e);
		}
	}
	else if(r.type == FXP_STATUS && StatusCode(&r) == FX_NO_SUCH_FILE)
		CachePut(&c->cache, path, &e);
	RespFree(&r);
	return e;
}

// the user's folder on the server, asked for once (REALPATH of "."); NULL when it cannot be had
static const char* Home(Conn_t* c)
{
	if(!c->home)
	{
		Resp_t r;
		if(PathCall(c, FXP_REALPATH, ".", &r))
		{
			Rd_t rd;
			uint32_t count, len;
			const uint8_t* s;
			rd.p = r.p;
			rd.n = r.n;
			rd.bad = 0;
			count = RdU32(&rd);
			s = RdString(&rd, &len);
			if(r.type == FXP_NAME && count >= 1 && !rd.bad && len > 0 && len < PATH_BYTES && (c->home = (char*)malloc(len + 1)) != NULL)
			{
				memcpy(c->home, s, len);
				c->home[len] = 0;
			}
			RespFree(&r);
		}
	}
	return c->home;
}

/* The path of a target on the server as the server takes it: "" and
 * "/~..." are below the user's folder. */
static int AbsolutePath(Conn_t* c, const char* path, char* out, size_t n)
{
	if(!path[0] || (path[0] == '/' && path[1] == '~' && (!path[2] || path[2] == '/')))
	{
		const char* home = Home(c);
		if(!home)
			return 0;
		if((size_t)snprintf(out, n, "%s/%s", home, path[0] ? path + 2 : "") >= n)
			return 0;
	}
	else if((size_t)snprintf(out, n, "%s", path) >= n)
		return 0;
	PathClean(out);
	return 1;
}

/* The kind, size and time of an absolute path: from what a listing told, or
 * asked for. */
static Entry_t Lookup(Conn_t* c, const char* abs)
{
	const Slot_t* s = CacheFind(&c->cache, abs);
	return s ? s->e : StatRemote(c, abs);
}

int OS_RemoteStat(const char* path, OsNativeStat_t* out)
{
	Target_t t;
	Conn_t* c;
	char abs[PATH_BYTES];
	Entry_t e;
	if(!ParseUrl(path, 0, &t) || !(c = Acquire(&t)))
		return OS_NATIVE_NONE;
	memset(&e, 0, sizeof e);
	if(AbsolutePath(c, t.path, abs, sizeof abs))
		e = Lookup(c, abs);
	Release(c);
	if(e.kind != K_FILE && e.kind != K_DIR)
		return OS_NATIVE_NONE;
	if(out)
	{
		out->size = e.size;
		out->mtime = e.mtime;
	}
	return e.kind;
}

// ---- listing a folder --------------------------------------------------------------------------

typedef struct Name
{
	char* name;
	uint8_t isDir;
} Name_t;

typedef struct Names
{
	Name_t* items;
	size_t count, cap;
} Names_t;

static int NamesAdd(Names_t* l, const char* name, size_t len, int isDir)
{
	if(l->count == l->cap)
	{
		size_t cap = l->cap ? l->cap * 2 : 64;
		Name_t* grown = (Name_t*)realloc(l->items, cap * sizeof *grown);
		if(!grown)
			return 0;
		l->items = grown;
		l->cap = cap;
	}
	l->items[l->count].name = (char*)malloc(len + 1);
	if(!l->items[l->count].name)
		return 0;
	memcpy(l->items[l->count].name, name, len);
	l->items[l->count].name[len] = 0;
	l->items[l->count].isDir = (uint8_t)isDir;
	l->count++;
	return 1;
}

static void NamesFree(Names_t* l)
{
	size_t i;
	for(i = 0; i < l->count; i++)
		free(l->items[i].name);
	free(l->items);
	memset(l, 0, sizeof *l);
}

/* One entry of a listing into `l` and the cache: a link or an entry of
 * unknown kind is asked for (STAT follows the link); what is neither a file
 * nor a folder is left out.  0 when memory ran out. */
static int ListEntry(Conn_t* c, const char* dir, const uint8_t* name, uint32_t len, const Attrs_t* a, Names_t* l)
{
	char path[PATH_BYTES];
	Entry_t e = EntryOf(a);
	if(!len || len >= 0x400 || memchr(name, '/', len) || memchr(name, 0, len) || (len == 1 && name[0] == '.') || (len == 2 && name[0] == '.' && name[1] == '.'))
		return 1;
	if(snprintf(path, sizeof path, "%s%s%.*s", dir, dir[1] ? "/" : "", (int)len, (const char*)name) >= (int)sizeof path)
		return 1;
	if(e.kind == K_LINK || e.kind == K_UNKNOWN)
		e = StatRemote(c, path);
	else if(e.kind == K_FILE || e.kind == K_DIR)
		CachePut(&c->cache, path, &e);
	if(e.kind != K_FILE && e.kind != K_DIR)
		return 1;
	return NamesAdd(l, (const char*)name, len, e.kind == K_DIR);
}

// the entries of an absolute folder into `l`; 0 when it cannot be read
static int ListRemote(Conn_t* c, const char* dir, Names_t* l)
{
	Resp_t r;
	uint8_t handle[256];
	uint32_t hlen = 0, i, count, len;
	Rd_t rd;
	Out_t b;
	uint32_t id;
	int ok = 1;
	if(!PathCall(c, FXP_OPENDIR, dir, &r))
		return 0;
	rd.p = r.p;
	rd.n = r.n;
	rd.bad = 0;
	if(r.type == FXP_HANDLE)
	{
		const uint8_t* h = RdString(&rd, &len);
		if(!rd.bad && len <= sizeof handle)
		{
			memcpy(handle, h, len);
			hlen = len;
		}
	}
	RespFree(&r);
	if(!hlen)
		return 0;
	while(ok && l->count < MAX_ENTRIES)
	{
		id = Begin(c, &b, FXP_READDIR);
		OutString(&b, handle, hlen);
		if(!Call(c, &b, id, &r))
		{
			ok = 0;
			break;
		}
		if(r.type != FXP_NAME)
		{ // the end of the folder, or why it cannot be read on
			ok = r.type == FXP_STATUS && StatusCode(&r) == FX_EOF;
			RespFree(&r);
			break;
		}
		rd.p = r.p;
		rd.n = r.n;
		rd.bad = 0;
		count = RdU32(&rd);
		for(i = 0; i < count && !rd.bad && ok; i++)
		{
			const uint8_t* name = RdString(&rd, &len);
			uint32_t longLen;
			Attrs_t a;
			RdString(&rd, &longLen);
			if(!rd.bad && RdAttrs(&rd, &a))
				ok = ListEntry(c, dir, name, len, &a, l);
		}
		ok = ok && !rd.bad;
		RespFree(&r);
	}
	if(c->up)
	{ // (the answer is of no interest)
		id = Begin(c, &b, FXP_CLOSE);
		OutString(&b, handle, hlen);
		if(Call(c, &b, id, &r))
			RespFree(&r);
	}
	return ok;
}

int OS_RemoteList(const char* dir, OsNativeListFn fn, void* ctx)
{
	Target_t t;
	Conn_t* c;
	char abs[PATH_BYTES];
	Names_t names;
	size_t i;
	int ok;
	memset(&names, 0, sizeof names);
	if(!ParseUrl(dir, 0, &t) || !(c = Acquire(&t)))
		return -1;
	ok = AbsolutePath(c, t.path, abs, sizeof abs) && ListRemote(c, abs, &names);
	Release(c);
	if(!ok)
	{
		NamesFree(&names);
		return -1;
	}
	for(i = 0; i < names.count; i++) // (the connection is free: the engine lists the folders inside this one from here)
		fn(ctx, names.items[i].name, names.items[i].isDir);
	i = names.count;
	NamesFree(&names);
	return (int)i;
}

// ---- reading a file ----------------------------------------------------------------------------

struct OsRemoteFile
{
	Conn_t* c;
	uint32_t gen;          // the session the handle is of
	char path[PATH_BYTES]; // on the server, to open it again
	uint8_t handle[256];
	uint32_t handleLen;
	uint64_t size;
	uint64_t pos;
	uint8_t* ahead;   // what was read beyond the last read
	uint64_t aheadAt; // where it begins
	uint32_t aheadLen;
};

// opens the file for reading; 0 when the server will not
static int OpenHandle(Conn_t* c, OsRemoteFile_t* f)
{
	Out_t b;
	Resp_t r;
	uint32_t id = Begin(c, &b, FXP_OPEN);
	int ok = 0;
	OutString(&b, f->path, strlen(f->path));
	OutU32(&b, PF_READ);
	OutU32(&b, 0); // no attributes
	if(!Call(c, &b, id, &r))
		return 0;
	if(r.type == FXP_HANDLE)
	{
		Rd_t rd;
		uint32_t len;
		const uint8_t* h;
		rd.p = r.p;
		rd.n = r.n;
		rd.bad = 0;
		h = RdString(&rd, &len);
		if(!rd.bad && len <= sizeof f->handle)
		{
			memcpy(f->handle, h, len);
			f->handleLen = len;
			f->gen = c->gen;
			f->aheadLen = 0;
			ok = 1;
		}
	}
	RespFree(&r);
	return ok;
}

OsRemoteFile_t* OS_RemoteOpen(const char* path, uint64_t* size)
{
	Target_t t;
	Conn_t* c;
	OsRemoteFile_t* f;
	char abs[PATH_BYTES];
	Entry_t e;
	if(!ParseUrl(path, 0, &t) || !(c = Acquire(&t)))
		return NULL;
	f = (OsRemoteFile_t*)calloc(1, sizeof *f);
	if(!f || !AbsolutePath(c, t.path, abs, sizeof abs))
	{
		free(f);
		Release(c);
		return NULL;
	}
	e = Lookup(c, abs);
	snprintf(f->path, sizeof f->path, "%s", abs);
	f->c = c;
	f->size = e.size;
	if(e.kind != K_FILE || !OpenHandle(c, f))
	{
		free(f);
		f = NULL;
	}
	Release(c);
	if(f && size)
		*size = f->size;
	return f;
}

static uint32_t BlockLen(uint64_t total, uint32_t index)
{
	uint64_t at = (uint64_t)index * BLOCK;
	return total - at < BLOCK ? (uint32_t)(total - at) : BLOCK;
}

/* `n` bytes at `off` of the open file into `buf`, asked for in blocks
 * several at a time; the bytes got: fewer at the end of the file, or when
 * the session fails. */
static size_t FetchRemote(Conn_t* c, const OsRemoteFile_t* f, uint64_t off, uint8_t* buf, size_t n)
{
	size_t got = 0;
	while(got < n && c->up)
	{
		uint64_t want = n - got;
		uint32_t blocks = (uint32_t)((want + BLOCK - 1) / BLOCK), sent = 0, recvd = 0, i, first, id;
		uint32_t have[ROUND];
		uint64_t total;
		size_t usable = 0;
		int stop = 0;
		if(blocks > ROUND)
		{
			blocks = ROUND;
			want = (uint64_t)ROUND * BLOCK;
		}
		total = want;
		memset(have, 0, sizeof have);
		first = c->nextId + 1;
		c->nextId += blocks;
		while(recvd < blocks)
		{
			Resp_t r;
			Rd_t rd;
			while(sent < blocks && sent - recvd < WINDOW)
			{
				Out_t b;
				PacketBegin(&b, FXP_READ);
				OutU32(&b, first + sent);
				OutString(&b, f->handle, f->handleLen);
				OutU64(&b, off + got + (uint64_t)sent * BLOCK);
				OutU32(&b, BlockLen(total, sent));
				if(!Send(c, &b))
					return got;
				sent++;
			}
			if(!RecvAnswer(c, first, blocks, &id, &r))
				return got;
			i = id - first;
			rd.p = r.p;
			rd.n = r.n;
			rd.bad = 0;
			if(r.type == FXP_DATA)
			{
				uint32_t len;
				const uint8_t* d = RdString(&rd, &len);
				if(!rd.bad && len <= BlockLen(total, i))
				{
					memcpy(buf + got + (size_t)i * BLOCK, d, len);
					have[i] = len;
				}
				else
					stop = 1;
			}
			else if(!(r.type == FXP_STATUS && StatusCode(&r) == FX_EOF))
				stop = 1; // (an end of the file is a block without bytes)
			RespFree(&r);
			recvd++;
			if(stop)
				return got; // (the answers still to come are let go when the next one is waited for)
		}
		for(i = 0; i < blocks; i++)
		{ // the bytes that follow each other from the start
			usable += have[i];
			if(have[i] < BlockLen(total, i))
				break;
		}
		if(!usable)
			break;
		got += usable;
		if(i < blocks)
		{ // a short block: the end of the file, or a server that gave less than was asked for
			if(!have[i])
				break;
		}
	}
	return got;
}

uint32_t OS_RemoteRead(OsRemoteFile_t* f, void* buf, uint32_t n)
{
	uint8_t* out = (uint8_t*)buf;
	size_t done = 0;
	if(f->pos >= f->size)
		return 0;
	if(n > f->size - f->pos)
		n = (uint32_t)(f->size - f->pos);
	if(!n || !Hold(f->c))
		return 0;
	if(f->gen != f->c->gen && !OpenHandle(f->c, f))
	{ // the session was made again: the handle is of the old one
		Release(f->c);
		return 0;
	}
	while(done < n)
	{
		uint64_t at = f->pos + done;
		size_t left = n - done;
		if(f->aheadLen && at >= f->aheadAt && at < f->aheadAt + f->aheadLen)
		{
			size_t take = (size_t)(f->aheadAt + f->aheadLen - at);
			if(take > left)
				take = left;
			memcpy(out + done, f->ahead + (at - f->aheadAt), take);
			done += take;
		}
		else if(left >= CACHE)
		{ // a read of its own: into the caller's buffer
			size_t got = FetchRemote(f->c, f, at, out + done, left);
			done += got;
			if(got < left)
				break;
		}
		else
		{
			uint64_t more = f->size - at;
			size_t got;
			if(!f->ahead && !(f->ahead = (uint8_t*)malloc(CACHE)))
				break;
			got = FetchRemote(f->c, f, at, f->ahead, more < CACHE ? (size_t)more : CACHE);
			f->aheadAt = at;
			f->aheadLen = (uint32_t)got;
			if(!got)
				break;
		}
	}
	Release(f->c);
	f->pos += done;
	return (uint32_t)done;
}

int OS_RemoteSeek(OsRemoteFile_t* f, uint64_t pos)
{
	f->pos = pos;
	return 1;
}

void OS_RemoteClose(OsRemoteFile_t* f)
{
	if(!f)
		return;
	pthread_mutex_lock(&f->c->lock);
	if(f->c->up && f->gen == f->c->gen)
	{ // (the server's answer is of no interest)
		Out_t b;
		Resp_t r;
		uint32_t id = Begin(f->c, &b, FXP_CLOSE);
		OutString(&b, f->handle, f->handleLen);
		if(Call(f->c, &b, id, &r))
			RespFree(&r);
	}
	pthread_mutex_unlock(&f->c->lock);
	free(f->ahead);
	free(f);
}
