/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * plum.process: running programs, under the process module (internal; the
 * process module is written in Plumlang, src/stdlib/plum/process.plum).
 *
 * A program is started with a list of arguments and no shell: fork and
 * exec on POSIX, CreateProcessW on Windows (with the arguments quoted as
 * its C runtime reads them back). Its standard input, output and error are
 * each a pipe, the program's own, or nothing.
 *
 * Waiting never holds up the other tasks. Our ends of the pipes don't
 * block; what a program writes is read into a buffer as it comes, from
 * every pipe at once, so it can't stall writing one pipe while we wait on
 * another. With one pipe to wait on (POSIX), the task waits on it through
 * the scheduler (plum_native_wait_io); with more, or for the program to
 * end, or on Windows (whose pipes the scheduler can't wait on), it sleeps
 * a little at a time (plum_native_sleep), 1 ms at first and up to 20 ms,
 * and looks again.
 *
 * In the browser (make wasm) there are no programs to run: start throws.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "stdlib/native.h"

#include "stdlib/platform.h"
#include "util/alloc.h"
#include "vm/table.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <wchar.h>
#include <wctype.h>
#include <windows.h>
typedef HANDLE pipe_t;
#define NO_PIPE NULL
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
typedef int pipe_t;
#define NO_PIPE (-1)
#endif

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

#define MAX_OUTPUT ((size_t)1 << 30) /* what one pipe may hold unread */
#define CHUNK      65536

/* One of a program's outputs, and what has come out of it unread. */
typedef struct Stream {
    pipe_t fd; /* our end; NO_PIPE once closed, or if it isn't a pipe */
    bool piped;
    char *data;
    size_t len;
    size_t cap;
} Stream;

typedef struct Proc {
    char *name; /* the program, for messages */
    long pid;
#if defined(_WIN32)
    HANDLE handle;
#endif
    pipe_t in; /* our end of its standard input */
    bool in_piped;
    Stream out, err;
    bool exited;
    int code;
} Proc;

typedef struct Procs {
    Proc **items;
    size_t len;
    size_t cap;
} Procs;

static const char procs_key = 0;

/* ------------------------------------------------------------------ */
/* Pipes and processes, for each system                                */
/* ------------------------------------------------------------------ */

static void close_pipe(pipe_t *fd) {
    if (*fd != NO_PIPE) {
#if defined(_WIN32)
        CloseHandle(*fd);
#else
        close(*fd);
#endif
        *fd = NO_PIPE;
    }
}

static bool append(Stream *s, const char *bytes, size_t len) {
    if (s->len + len > MAX_OUTPUT) {
        return false;
    }
    if (s->len + len > s->cap) {
        size_t cap = s->cap < CHUNK ? CHUNK : s->cap;
        while (cap < s->len + len) {
            cap *= 2;
        }
        s->data = plum_realloc(s->data, cap);
        s->cap = cap;
    }
    memcpy(s->data + s->len, bytes, len);
    s->len += len;
    return true;
}

/*
 * Read what the pipe has now into the buffer: 1 if something came, 0 if
 * nothing is there yet, -1 at its end (the pipe is closed then), -2 if
 * the buffer is full.
 */
static int stream_read(Stream *s) {
    if (s->fd == NO_PIPE) {
        return -1;
    }
    char buf[CHUNK];
#if defined(_WIN32)
    DWORD avail = 0;
    if (!PeekNamedPipe(s->fd, NULL, 0, NULL, &avail, NULL)) {
        close_pipe(&s->fd); /* broken: the program closed its end */
        return -1;
    }
    if (avail == 0) {
        return 0;
    }
    DWORD got = 0;
    if (!ReadFile(s->fd, buf, avail < (DWORD)CHUNK ? avail : (DWORD)CHUNK, &got, NULL) ||
        got == 0) {
        close_pipe(&s->fd);
        return -1;
    }
    size_t len = got;
#else
    ssize_t got = read(s->fd, buf, sizeof buf);
    if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
        return 0;
    }
    if (got <= 0) {
        close_pipe(&s->fd);
        return -1;
    }
    size_t len = (size_t)got;
#endif
    return append(s, buf, len) ? 1 : -2;
}

/* Write some of `bytes` to the program's input: how much (0 if the pipe
 * is full now), or -1 if the program closed it. */
static long input_write(Proc *p, const char *bytes, size_t len) {
    size_t chunk = len < 4096 ? len : 4096;
#if defined(_WIN32)
    DWORD wrote = 0;
    if (!WriteFile(p->in, bytes, (DWORD)chunk, &wrote, NULL)) {
        return -1;
    }
    return (long)wrote;
#else
    ssize_t wrote = write(p->in, bytes, chunk);
    if (wrote < 0) {
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? 0 : -1;
    }
    return (long)wrote;
#endif
}

/* Has it ended? Collects its exit code without waiting. */
static bool proc_ended(Proc *p) {
    if (p->exited) {
        return true;
    }
#if defined(_WIN32)
    if (WaitForSingleObject(p->handle, 0) != WAIT_OBJECT_0) {
        return false;
    }
    DWORD code = 0;
    GetExitCodeProcess(p->handle, &code);
    p->code = (int)code;
#else
    int status = 0;
    pid_t r = waitpid((pid_t)p->pid, &status, WNOHANG);
    if (r == 0 || (r < 0 && errno == EINTR)) {
        return false;
    }
    if (r < 0) {
        p->code = -1; /* not ours to wait for any more */
    } else if (WIFEXITED(status)) {
        p->code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        p->code = 128 + WTERMSIG(status); /* as a shell reports it */
    } else {
        return false;
    }
#endif
    p->exited = true;
    return true;
}

static void proc_kill(Proc *p) {
    if (p->exited) {
        return;
    }
#if defined(_WIN32)
    TerminateProcess(p->handle, 1);
#else
    kill((pid_t)p->pid, SIGKILL);
#endif
}

/* Stop it and wait for it to end (it can't refuse). */
static void proc_stop(Proc *p) {
    proc_kill(p);
#if defined(_WIN32)
    WaitForSingleObject(p->handle, 5000);
    proc_ended(p);
#else
    while (!p->exited) {
        int status = 0;
        pid_t r = waitpid((pid_t)p->pid, &status, 0);
        if (r < 0 && errno == EINTR) {
            continue;
        }
        p->exited = true;
        p->code = r < 0 ? -1 : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);
    }
#endif
    close_pipe(&p->in);
    close_pipe(&p->out.fd);
    close_pipe(&p->err.fd);
}

static void proc_free(Proc *p) {
    close_pipe(&p->in);
    close_pipe(&p->out.fd);
    close_pipe(&p->err.fd);
#if defined(_WIN32)
    if (p->handle != NULL) {
        CloseHandle(p->handle);
    }
#endif
    plum_free(p->out.data);
    plum_free(p->err.data);
    plum_free(p->name);
    plum_free(p);
}

static void procs_free(void *ptr) {
    Procs *ps = ptr;
    for (size_t i = 0; i < ps->len; i++) {
        proc_free(ps->items[i]);
    }
    plum_free(ps->items);
    plum_free(ps);
}

static Procs *procs_of(PlumNative *n) {
    void **slot = plum_native_program_data(n, &procs_key, procs_free);
    if (*slot == NULL) {
        *slot = plum_alloc_zeroed(1, sizeof(Procs));
    }
    return *slot;
}

/* ------------------------------------------------------------------ */
/* Starting a program                                                  */
/* ------------------------------------------------------------------ */

/* How each standard stream is set up. */
typedef enum Mode { MODE_PIPE, MODE_INHERIT, MODE_NULL, MODE_STDOUT } Mode;

static bool mode_of(PlumNative *n, const char *stream, PlumValue v, bool stdout_ok, Mode *mode) {
    const char *m = plum_as_string(v)->chars;
    if (strcmp(m, "pipe") == 0) {
        *mode = MODE_PIPE;
    } else if (strcmp(m, "inherit") == 0) {
        *mode = MODE_INHERIT;
    } else if (strcmp(m, "null") == 0) {
        *mode = MODE_NULL;
    } else if (stdout_ok && strcmp(m, "stdout") == 0) {
        *mode = MODE_STDOUT;
    } else {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "start: %s: \"%s\" isn't a way to connect it; use \"pipe\", "
                                 "\"inherit\"%s or \"null\"",
                                 stream, m, stdout_ok ? ", \"stdout\"" : "");
    }
    return true;
}

/* The changes to the environment: "NAME=value" for each, owned. */
typedef struct EnvChanges {
    char **items;
    size_t len;
} EnvChanges;

static void env_changes_free(EnvChanges *e) {
    for (size_t i = 0; i < e->len; i++) {
        plum_free(e->items[i]);
    }
    plum_free(e->items);
}

static bool env_changes(PlumNative *n, PlumValue map, EnvChanges *out) {
    const PlumTable *t = plum_as_table(map);
    out->items = plum_alloc_zeroed(t->count + 1, sizeof(char *));
    out->len = 0;
    int64_t pos = 0;
    const PlumTableEntry *e;
    while ((e = plum_table_next(t, &pos)) != NULL) {
        const PlumString *k = plum_as_string(e->key);
        const PlumString *v = plum_as_string(e->value);
        if (k->len == 0 || memchr(k->chars, '=', k->len) != NULL ||
            memchr(k->chars, '\0', k->len) != NULL || memchr(v->chars, '\0', v->len) != NULL) {
            env_changes_free(out);
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "start: env: '%s' isn't a variable's name, or its value "
                                     "has a zero byte",
                                     k->chars);
        }
        char *item = plum_alloc(k->len + v->len + 2);
        memcpy(item, k->chars, k->len);
        item[k->len] = '=';
        memcpy(item + k->len + 1, v->chars, v->len + 1);
        out->items[out->len++] = item;
    }
    return true;
}

#if defined(__EMSCRIPTEN__)

static bool spawn(PlumNative *n, Proc *p, const PlumList *argv, const char *cwd,
                  const EnvChanges *env, bool clear_env, Mode modes[3]) {
    (void)p;
    (void)argv;
    (void)cwd;
    (void)env;
    (void)clear_env;
    (void)modes;
    return plum_native_throw(n, PLUM_ERROR_IO,
                             "start: programs can't be run in the browser (wasm)");
}

#elif defined(_WIN32)

static wchar_t *wide(const char *s) {
    int len = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (len <= 0) {
        return NULL;
    }
    wchar_t *w = plum_alloc_zeroed((size_t)len, sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, len);
    return w;
}

/* Grow `buf` to hold `len` more bytes. */
static void put(char **buf, size_t *used, size_t *cap, const char *s, size_t len) {
    if (*used + len + 1 > *cap) {
        while (*used + len + 1 > *cap) {
            *cap = *cap < 256 ? 256 : *cap * 2;
        }
        *buf = plum_realloc(*buf, *cap);
    }
    memcpy(*buf + *used, s, len);
    *used += len;
    (*buf)[*used] = '\0';
}

/*
 * The command line, each argument quoted so that the C runtime (and
 * CommandLineToArgvW) reads it back as it was: in quotes if it is empty or
 * has a space, a tab or a quote; a quote and the backslashes before it
 * escaped with backslashes, as are the backslashes before the closing
 * quote.
 */
static char *command_line(const PlumList *argv) {
    char *buf = NULL;
    size_t used = 0, cap = 0;
    for (size_t i = 0; i < argv->len; i++) {
        const PlumString *a = plum_as_string(argv->items[i]);
        if (i > 0) {
            put(&buf, &used, &cap, " ", 1);
        }
        if (a->len > 0 && strpbrk(a->chars, " \t\n\v\"") == NULL) {
            put(&buf, &used, &cap, a->chars, a->len);
            continue;
        }
        put(&buf, &used, &cap, "\"", 1);
        size_t slashes = 0;
        for (size_t k = 0; k < a->len; k++) {
            char c = a->chars[k];
            if (c == '\\') {
                slashes++;
                continue;
            }
            size_t times = c == '"' ? slashes * 2 + 1 : slashes;
            for (size_t s = 0; s < times; s++) {
                put(&buf, &used, &cap, "\\", 1);
            }
            slashes = 0;
            put(&buf, &used, &cap, &c, 1);
        }
        for (size_t s = 0; s < slashes * 2; s++) {
            put(&buf, &used, &cap, "\\", 1);
        }
        put(&buf, &used, &cap, "\"", 1);
    }
    return buf;
}

/* Is `entry` ("NAME=value") the variable of `change`? Names ignore case here. */
static bool same_wide_name(const wchar_t *entry, const wchar_t *change) {
    for (;; entry++, change++) {
        if (towupper(*entry) != towupper(*change)) {
            return false;
        }
        if (*entry == L'=' || *entry == L'\0') {
            return *entry == L'=';
        }
    }
}

static void put_wide(wchar_t **buf, size_t *used, size_t *cap, const wchar_t *s, size_t len) {
    while (*used + len > *cap) {
        *cap = *cap < 256 ? 256 : *cap * 2;
        *buf = plum_realloc_array(*buf, *cap, sizeof(wchar_t));
    }
    memcpy(*buf + *used, s, len * sizeof(wchar_t));
    *used += len;
}

/* The environment block for CreateProcessW: this one's, changed. */
static wchar_t *environment_block(const EnvChanges *env, bool clear_env) {
    wchar_t **changes = plum_alloc_zeroed(env->len + 1, sizeof(wchar_t *));
    for (size_t i = 0; i < env->len; i++) {
        changes[i] = wide(env->items[i]);
    }
    wchar_t *buf = NULL;
    size_t used = 0, cap = 0;
    if (!clear_env) {
        wchar_t *all = GetEnvironmentStringsW();
        for (wchar_t *e = all; e != NULL && *e != L'\0'; e += wcslen(e) + 1) {
            bool replaced = false;
            for (size_t i = 0; i < env->len && !replaced; i++) {
                replaced = changes[i] != NULL && same_wide_name(e, changes[i]);
            }
            if (!replaced) {
                put_wide(&buf, &used, &cap, e, wcslen(e) + 1);
            }
        }
        if (all != NULL) {
            FreeEnvironmentStringsW(all);
        }
    }
    for (size_t i = 0; i < env->len; i++) {
        if (changes[i] != NULL) {
            put_wide(&buf, &used, &cap, changes[i], wcslen(changes[i]) + 1);
        }
        plum_free(changes[i]);
    }
    plum_free(changes);
    put_wide(&buf, &used, &cap, L"\0\0", 2); /* the end: an empty one */
    return buf;
}

/* An inheritable copy of `h` for the program. */
static HANDLE inheritable(HANDLE h) {
    HANDLE copy = NULL;
    if (h == NULL || h == INVALID_HANDLE_VALUE ||
        !DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &copy, 0, TRUE,
                         DUPLICATE_SAME_ACCESS)) {
        return NULL;
    }
    return copy;
}

static bool spawn(PlumNative *n, Proc *p, const PlumList *argv, const char *cwd,
                  const EnvChanges *env, bool clear_env, Mode modes[3]) {
    const char *program = plum_as_string(argv->items[0])->chars;
    size_t plen = strlen(program);
    if (plen >= 4 &&
        (_stricmp(program + plen - 4, ".bat") == 0 || _stricmp(program + plen - 4, ".cmd") == 0)) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "start: '%s' is a batch file, which cmd.exe reads with quoting "
                                 "rules of its own; run [\"cmd\", \"/c\", ...] yourself if you "
                                 "must",
                                 program);
    }
    HANDLE child[3] = {NULL, NULL, NULL};
    HANDLE ours[3] = {NULL, NULL, NULL};
    static const DWORD std_ids[3] = {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    bool ok = true;
    for (int i = 0; i < 3 && ok; i++) {
        if (modes[i] == MODE_PIPE) {
            SECURITY_ATTRIBUTES sa = {(DWORD)sizeof sa, NULL, TRUE};
            HANDLE r = NULL, w = NULL;
            ok = CreatePipe(&r, &w, &sa, CHUNK) != 0;
            if (ok) {
                child[i] = i == 0 ? r : w;
                ours[i] = i == 0 ? w : r;
                SetHandleInformation(ours[i], HANDLE_FLAG_INHERIT, 0);
                if (i == 0) {
                    DWORD mode = PIPE_READMODE_BYTE | PIPE_NOWAIT;
                    SetNamedPipeHandleState(ours[i], &mode, NULL, NULL);
                }
            }
        } else if (modes[i] == MODE_NULL) {
            SECURITY_ATTRIBUTES sa = {(DWORD)sizeof sa, NULL, TRUE};
            child[i] = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
            ok = child[i] != INVALID_HANDLE_VALUE;
            if (!ok) {
                child[i] = NULL;
            }
        } else if (modes[i] == MODE_STDOUT) {
            child[i] = inheritable(child[1]);
        } else {
            child[i] = inheritable(GetStdHandle(std_ids[i]));
        }
    }
    char *line = command_line(argv);
    wchar_t *wline = line != NULL ? wide(line) : NULL;
    wchar_t *wcwd = NULL;
    if (cwd != NULL) {
        wchar_t *given = wide(cwd);
        wcwd = given != NULL ? _wfullpath(NULL, given, 0) : NULL; /* malloc'd */
        plum_free(given);
    }
    wchar_t *wenv = env->len > 0 || clear_env ? environment_block(env, clear_env) : NULL;
    DWORD err = 0;
    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof pi);
    if (!ok) {
        err = GetLastError();
    } else if (wline == NULL || wcslen(wline) >= 32767) {
        err = ERROR_FILENAME_EXCED_RANGE;
        ok = false;
    } else {
        STARTUPINFOW si;
        memset(&si, 0, sizeof si);
        si.cb = (DWORD)sizeof si;
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = child[0];
        si.hStdOutput = child[1];
        si.hStdError = child[2];
        ok = CreateProcessW(NULL, wline, NULL, NULL, TRUE, CREATE_UNICODE_ENVIRONMENT, wenv, wcwd,
                            &si, &pi) != 0;
        if (!ok) {
            err = GetLastError();
        }
    }
    for (int i = 0; i < 3; i++) {
        if (child[i] != NULL) {
            CloseHandle(child[i]);
        }
    }
    plum_free(line);
    plum_free(wline);
    free(wcwd);
    plum_free(wenv);
    if (!ok) {
        for (int i = 0; i < 3; i++) {
            if (ours[i] != NULL) {
                CloseHandle(ours[i]);
            }
        }
        char text[256];
        if (FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, err, 0,
                           text, sizeof text, NULL) == 0) {
            snprintf(text, sizeof text, "error %lu", (unsigned long)err);
        }
        size_t tl = strlen(text);
        while (tl > 0 && (text[tl - 1] == '\n' || text[tl - 1] == '\r' || text[tl - 1] == '.')) {
            text[--tl] = '\0';
        }
        return plum_native_throw(n, PLUM_ERROR_IO, "start: '%s' can't be run: %s", program, text);
    }
    CloseHandle(pi.hThread);
    p->handle = pi.hProcess;
    p->pid = (long)pi.dwProcessId;
    p->in = ours[0];
    p->out.fd = ours[1];
    p->err.fd = ours[2];
    return true;
}

#else /* POSIX */

static bool cloexec_pipe(int fds[2]) {
    if (pipe(fds) != 0) {
        return false;
    }
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    return true;
}

static void nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
}

/* In the child, after fork: report why it failed and end. */
static void child_fail(int report, int stage) {
    int msg[2] = {errno, stage};
    ssize_t r = write(report, msg, sizeof msg);
    (void)r;
    _exit(127);
}

extern char **environ;

/* Is `entry` ("NAME=value") the variable of `change`? */
static bool same_name(const char *entry, const char *change) {
    for (;; entry++, change++) {
        if (*entry != *change) {
            return false;
        }
        if (*entry == '=' || *entry == '\0') {
            return *entry == '=';
        }
    }
}

static bool spawn(PlumNative *n, Proc *p, const PlumList *argv, const char *cwd,
                  const EnvChanges *env, bool clear_env, Mode modes[3]) {
    const char *program = plum_as_string(argv->items[0])->chars;
    int child[3] = {-1, -1, -1};
    int ours[3] = {-1, -1, -1};
    int report[2] = {-1, -1};
    bool ok = cloexec_pipe(report);
    for (int i = 0; i < 3 && ok; i++) {
        if (modes[i] == MODE_PIPE) {
            int fds[2];
            ok = cloexec_pipe(fds);
            if (ok) {
                child[i] = i == 0 ? fds[0] : fds[1];
                ours[i] = i == 0 ? fds[1] : fds[0];
                nonblocking(ours[i]);
            }
        } else if (modes[i] == MODE_NULL) {
            child[i] = open("/dev/null", i == 0 ? O_RDONLY : O_WRONLY);
            ok = child[i] >= 0;
            if (ok) {
                fcntl(child[i], F_SETFD, FD_CLOEXEC);
            }
        }
    }
    /* everything the child needs, made before fork */
    char **cargv = plum_alloc_zeroed(argv->len + 1, sizeof(char *));
    for (size_t i = 0; i < argv->len; i++) {
        cargv[i] = plum_as_string(argv->items[i])->chars;
    }
    char **cenv = NULL;
    if (env->len > 0 || clear_env) {
        size_t count = 0;
        for (char **e = environ; !clear_env && e != NULL && *e != NULL; e++) {
            count++;
        }
        cenv = plum_alloc_zeroed(count + env->len + 1, sizeof(char *));
        size_t k = 0;
        for (char **e = environ; !clear_env && e != NULL && *e != NULL; e++) {
            bool replaced = false;
            for (size_t i = 0; i < env->len && !replaced; i++) {
                replaced = same_name(*e, env->items[i]);
            }
            if (!replaced) {
                cenv[k++] = *e;
            }
        }
        for (size_t i = 0; i < env->len; i++) {
            cenv[k++] = env->items[i];
        }
    }
    int err = ok ? 0 : errno;
    int stage = 0;
    pid_t pid = -1;
    if (ok) {
        pid = fork();
        if (pid == 0) {
            /* the child: only async-signal-safe calls from here */
            signal(SIGPIPE, SIG_DFL); /* plum ignores it; the program shouldn't */
            for (int i = 0; i < 3; i++) {
                int from = modes[i] == MODE_STDOUT ? 1 : child[i];
                if (from < 0) {
                    continue; /* inherited */
                }
                if (from == i) {
                    fcntl(i, F_SETFD, 0);
                } else if (dup2(from, i) < 0) {
                    child_fail(report[1], 0);
                }
            }
            if (cwd != NULL && chdir(cwd) != 0) {
                child_fail(report[1], 1);
            }
            if (cenv != NULL) {
                environ = cenv;
            }
            execvp(cargv[0], cargv);
            child_fail(report[1], 2);
        }
        if (pid < 0) {
            err = errno;
            ok = false;
        }
    }
    for (int i = 0; i < 3; i++) {
        if (child[i] >= 0) {
            close(child[i]);
        }
    }
    if (report[1] >= 0) {
        close(report[1]);
    }
    if (ok) {
        /* the report pipe closes on exec; a message on it is a failure */
        int msg[2];
        ssize_t got;
        do {
            got = read(report[0], msg, sizeof msg);
        } while (got < 0 && errno == EINTR);
        if (got == (ssize_t)sizeof msg) {
            err = msg[0];
            stage = msg[1];
            ok = false;
            int status;
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
                /* collect it */
            }
        }
    }
    if (report[0] >= 0) {
        close(report[0]);
    }
    plum_free(cargv);
    plum_free(cenv);
    if (!ok) {
        for (int i = 0; i < 3; i++) {
            if (ours[i] >= 0) {
                close(ours[i]);
            }
        }
        if (stage == 1) {
            return plum_native_throw(n, PLUM_ERROR_IO, "start: '%s' can't be run in '%s': %s",
                                     program, cwd, strerror(err));
        }
        return plum_native_throw(n, PLUM_ERROR_IO, "start: '%s' can't be run: %s", program,
                                 strerror(err));
    }
    p->pid = (long)pid;
    p->in = ours[0];
    p->out.fd = ours[1];
    p->err.fd = ours[2];
    return true;
}

#endif

/*
 * start(argv, cwd, env, clear_env, stdin, stdout, stderr) -> id
 * (cwd "" for this program's; env {:} for no changes)
 */
static bool pr_start(ARGS) {
    (void)argc;
    const PlumList *argv = plum_as_list(args[0]);
    const PlumString *cwd = plum_as_string(args[1]);
    if (argv->len == 0) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "start: the command is empty; give the program and its arguments, "
                                 "like [\"git\", \"status\"]");
    }
    for (size_t i = 0; i < argv->len; i++) {
        const PlumString *a = plum_as_string(argv->items[i]);
        if (memchr(a->chars, '\0', a->len) != NULL) {
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "start: argument %zu contains a zero byte", i + 1);
        }
    }
    if (plum_as_string(argv->items[0])->len == 0) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "start: the program's name is empty");
    }
    if (memchr(cwd->chars, '\0', cwd->len) != NULL) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "start: cwd contains a zero byte");
    }
    Mode modes[3];
    if (!mode_of(n, "stdin", args[4], false, &modes[0]) ||
        !mode_of(n, "stdout", args[5], false, &modes[1]) ||
        !mode_of(n, "stderr", args[6], true, &modes[2])) {
        return false;
    }
    EnvChanges env;
    if (!env_changes(n, args[2], &env)) {
        return false;
    }
#if !defined(_WIN32)
    /* writing to a program that has ended is an error to report, not a
     * signal that ends plum (as for sockets, net.c) */
    signal(SIGPIPE, SIG_IGN);
#endif
    /* what plum printed comes before what the program prints */
    fflush(plum_native_out(n));
    fflush(plum_native_err(n));
    Proc *p = plum_alloc_zeroed(1, sizeof *p);
    p->in = p->out.fd = p->err.fd = NO_PIPE;
    bool ok =
        spawn(n, p, argv, cwd->len > 0 ? cwd->chars : NULL, &env, plum_as_bool(args[3]), modes);
    env_changes_free(&env);
    if (!ok) {
        plum_free(p);
        return false;
    }
    p->in_piped = modes[0] == MODE_PIPE;
    p->out.piped = modes[1] == MODE_PIPE;
    p->err.piped = modes[2] == MODE_PIPE;
    const PlumString *name = plum_as_string(argv->items[0]);
    p->name = plum_strndup(name->chars, name->len);
    Procs *ps = procs_of(n);
    if (ps->len == ps->cap) {
        ps->cap = ps->cap < 8 ? 8 : ps->cap * 2;
        ps->items = plum_realloc_array(ps->items, ps->cap, sizeof *ps->items);
    }
    ps->items[ps->len++] = p;
    *result = plum_int((int64_t)ps->len);
    return true;
}

/* ------------------------------------------------------------------ */
/* Waiting                                                             */
/* ------------------------------------------------------------------ */

/* What a call keeps across its waits. */
typedef struct Waiting {
    double deadline; /* on plum_os_monotonic(); 0: none */
    double delay;    /* the next sleep */
    double sleeping; /* the sleep under way, or 0 */
    size_t sent;     /* of the input */
} Waiting;

static bool check_timeout(PlumNative *n, const char *who, double timeout) {
    if (!(timeout >= 0 && timeout <= 1e7)) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the timeout must be 0 (none) to 10,000,000 seconds", who);
    }
    return true;
}

/* The call's state, made the first time; false if a sleep under way
 * isn't over (return false: the call is made again). */
static bool waiting(PlumNative *n, double timeout, Waiting **out) {
    void **state = plum_native_call_state(n, plum_free);
    if (*state == NULL) {
        Waiting *w = plum_alloc_zeroed(1, sizeof *w);
        w->deadline = timeout > 0 ? plum_os_monotonic() + timeout : 0;
        w->delay = 0.001;
        *state = w;
    }
    Waiting *w = *state;
    *out = w;
    if (w->sleeping > 0) {
        if (!plum_native_sleep(n, w->sleeping)) {
            return false;
        }
        w->sleeping = 0;
    }
    return true;
}

/* Read what every output has now; true if anything came. -2 as for
 * stream_read if a buffer is full. */
static int pump(Proc *p) {
    int any = 0;
    Stream *streams[2] = {&p->out, &p->err};
    for (int i = 0; i < 2; i++) {
        int r;
        while ((r = stream_read(streams[i])) == 1) {
            any = 1;
        }
        if (r == -2) {
            return -2;
        }
    }
    return any;
}

/*
 * Wait until something may have happened: 1 to look again, 0 if the task
 * gave way (return false), -1 when the time is up. `writing`: the input
 * is waited on too; `ending`: the end of the program is.
 */
static int wait_more(PlumNative *n, Proc *p, Waiting *w, bool writing, bool ending) {
    double now = plum_os_monotonic();
    if (w->deadline > 0 && now >= w->deadline) {
        return -1;
    }
#if !defined(_WIN32)
    if (!ending) {
        int fds[3], count = 0;
        bool write_fd = false;
        if (writing && p->in != NO_PIPE) {
            fds[count++] = p->in;
            write_fd = true;
        }
        if (p->out.fd != NO_PIPE) {
            fds[count++] = p->out.fd;
        }
        if (p->err.fd != NO_PIPE) {
            fds[count++] = p->err.fd;
        }
        if (count == 1) {
            int r =
                plum_native_wait_io(n, fds[0], write_fd, w->deadline > 0 ? w->deadline - now : 0);
            return r;
        }
    }
#else
    (void)p;
    (void)writing;
    (void)ending;
#endif
    double d = w->delay;
    if (w->deadline > 0 && now + d > w->deadline) {
        d = w->deadline - now;
    }
    if (d < 0.0001) {
        d = 0.0001;
    }
    w->delay = w->delay * 2 > 0.02 ? 0.02 : w->delay * 2;
    w->sleeping = d;
    if (!plum_native_sleep(n, d)) {
        return 0;
    }
    w->sleeping = 0;
    return 1;
}

static Proc *proc_arg(PlumNative *n, PlumValue v) {
    Procs *ps = procs_of(n);
    int64_t id = plum_as_int(v);
    if (id < 1 || (size_t)id > ps->len) {
        plum_native_throw(n, PLUM_ERROR_VALUE, "process: %lld isn't a started program",
                          (long long)id);
        return NULL;
    }
    return ps->items[id - 1];
}

static bool too_much(PlumNative *n, const char *who, Proc *p) {
    proc_stop(p);
    return plum_native_throw(n, PLUM_ERROR_IO,
                             "%s: '%s' wrote more than 1 GB without it being read; it was stopped",
                             who, p->name);
}

static Stream *stream_arg(PlumNative *n, const char *who, Proc *p, PlumValue which) {
    Stream *s = plum_as_int(which) == 2 ? &p->err : &p->out;
    if (!s->piped) {
        const char *name = s == &p->err ? "stderr" : "stdout";
        plum_native_throw(n, PLUM_ERROR_VALUE,
                          "%s: the %s of '%s' isn't a pipe; start it with %s: \"pipe\"", who, name,
                          p->name, name);
        return NULL;
    }
    return s;
}

static void drop_front(Stream *s, size_t len) {
    if (s->len == 0) {
        return; /* data may be NULL: nothing came */
    }
    memmove(s->data, s->data + len, s->len - len);
    s->len -= len;
}

static PlumValue take(Stream *s, size_t len) {
    PlumValue v = plum_str_value(s->data != NULL ? s->data : "", len);
    drop_front(s, len);
    return v;
}

/* read_line(id, which, timeout) -> str?: the next line, without its end. */
static bool pr_read_line(ARGS) {
    (void)argc;
    Proc *p = proc_arg(n, args[0]);
    double timeout = plum_num(args[2]);
    Stream *s = p != NULL ? stream_arg(n, "read_line", p, args[1]) : NULL;
    Waiting *w;
    if (s == NULL || !check_timeout(n, "read_line", timeout) || !waiting(n, timeout, &w)) {
        return false;
    }
    for (;;) {
        int got = pump(p);
        if (got < 0) {
            return too_much(n, "read_line", p);
        }
        if (got > 0) {
            w->delay = 0.001;
        }
        char *nl = s->len > 0 ? memchr(s->data, '\n', s->len) : NULL;
        if (nl != NULL) {
            size_t len = (size_t)(nl - s->data);
            size_t cut = len > 0 && s->data[len - 1] == '\r' ? len - 1 : len;
            *result = plum_str_value(s->data, cut);
            drop_front(s, len + 1);
            return true;
        }
        if (s->fd == NO_PIPE) {
            *result = s->len > 0 ? take(s, s->len) : plum_none();
            return true;
        }
        int r = wait_more(n, p, w, false, false);
        if (r == 0) {
            return false;
        }
        if (r < 0) {
            return plum_native_throw(n, PLUM_ERROR_IO, "read_line: timed out after %g seconds",
                                     timeout);
        }
    }
}

/* read_all(id, which, timeout) -> str: everything up to the end. */
static bool pr_read_all(ARGS) {
    (void)argc;
    Proc *p = proc_arg(n, args[0]);
    double timeout = plum_num(args[2]);
    Stream *s = p != NULL ? stream_arg(n, "read_all", p, args[1]) : NULL;
    Waiting *w;
    if (s == NULL || !check_timeout(n, "read_all", timeout) || !waiting(n, timeout, &w)) {
        return false;
    }
    for (;;) {
        int got = pump(p);
        if (got < 0) {
            return too_much(n, "read_all", p);
        }
        if (got > 0) {
            w->delay = 0.001;
        }
        if (s->fd == NO_PIPE) {
            *result = take(s, s->len);
            return true;
        }
        int r = wait_more(n, p, w, false, false);
        if (r == 0) {
            return false;
        }
        if (r < 0) {
            return plum_native_throw(n, PLUM_ERROR_IO, "read_all: timed out after %g seconds",
                                     timeout);
        }
    }
}

static bool input_open(PlumNative *n, const char *who, Proc *p) {
    if (!p->in_piped) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the stdin of '%s' isn't a pipe; start it with stdin: "
                                 "\"pipe\"",
                                 who, p->name);
    }
    if (p->in == NO_PIPE) {
        return plum_native_throw(n, PLUM_ERROR_IO, "%s: the stdin of '%s' is closed", who, p->name);
    }
    return true;
}

/* write(id, text, timeout): all of it, reading the outputs meanwhile. */
static bool pr_write(ARGS) {
    (void)argc;
    Proc *p = proc_arg(n, args[0]);
    const PlumString *text = plum_as_string(args[1]);
    double timeout = plum_num(args[2]);
    Waiting *w;
    if (p == NULL || !input_open(n, "write", p) || !check_timeout(n, "write", timeout) ||
        !waiting(n, timeout, &w)) {
        return false;
    }
    while (w->sent < text->len) {
        long wrote = input_write(p, text->chars + w->sent, text->len - w->sent);
        if (wrote < 0) {
            close_pipe(&p->in);
            return plum_native_throw(n, PLUM_ERROR_IO, "write: '%s' closed its input", p->name);
        }
        w->sent += (size_t)wrote;
        int got = pump(p);
        if (got < 0) {
            return too_much(n, "write", p);
        }
        if (wrote > 0 || got > 0) {
            w->delay = 0.001;
            continue;
        }
        int r = wait_more(n, p, w, true, false);
        if (r == 0) {
            return false;
        }
        if (r < 0) {
            return plum_native_throw(n, PLUM_ERROR_IO, "write: timed out after %g seconds",
                                     timeout);
        }
    }
    *result = plum_none();
    return true;
}

static bool pr_close_input(ARGS) {
    (void)argc;
    Proc *p = proc_arg(n, args[0]);
    if (p == NULL) {
        return false;
    }
    close_pipe(&p->in);
    *result = plum_none();
    return true;
}

/* wait(id, timeout) -> int: its exit code, once it has ended. */
static bool pr_wait(ARGS) {
    (void)argc;
    Proc *p = proc_arg(n, args[0]);
    double timeout = plum_num(args[1]);
    Waiting *w;
    if (p == NULL || !check_timeout(n, "wait", timeout) || !waiting(n, timeout, &w)) {
        return false;
    }
    while (!proc_ended(p)) {
        /* keep reading its outputs, so it can't stall on a full pipe */
        int got = pump(p);
        if (got < 0) {
            return too_much(n, "wait", p);
        }
        int r = wait_more(n, p, w, false, true);
        if (r == 0) {
            return false;
        }
        if (r < 0) {
            return plum_native_throw(
                n, PLUM_ERROR_IO, "wait: '%s' is still running after %g seconds", p->name, timeout);
        }
    }
    pump(p);
    close_pipe(&p->in);
    *result = plum_int(p->code);
    return true;
}

static bool pr_kill(ARGS) {
    (void)argc;
    Proc *p = proc_arg(n, args[0]);
    if (p == NULL) {
        return false;
    }
    proc_kill(p);
    *result = plum_none();
    return true;
}

static bool pr_pid(ARGS) {
    (void)argc;
    Proc *p = proc_arg(n, args[0]);
    if (p == NULL) {
        return false;
    }
    *result = plum_int(p->pid);
    return true;
}

/*
 * collect(id, input, timeout) -> int: write `input` (then close the
 * input), read every output to its end, and wait for the program to end;
 * its exit code. When the time is up, the program is stopped.
 */
static bool pr_collect(ARGS) {
    (void)argc;
    Proc *p = proc_arg(n, args[0]);
    const PlumString *input = plum_as_string(args[1]);
    double timeout = plum_num(args[2]);
    Waiting *w;
    if (p == NULL || !check_timeout(n, "run", timeout) || !waiting(n, timeout, &w)) {
        return false;
    }
    for (;;) {
        bool progress = false;
        if (p->in != NO_PIPE) {
            if (w->sent < input->len) {
                long wrote = input_write(p, input->chars + w->sent, input->len - w->sent);
                if (wrote < 0) {
                    close_pipe(&p->in); /* it doesn't want the rest */
                } else {
                    w->sent += (size_t)wrote;
                    progress = wrote > 0;
                }
            }
            if (w->sent >= input->len) {
                close_pipe(&p->in);
            }
        }
        int got = pump(p);
        if (got < 0) {
            return too_much(n, "run", p);
        }
        if (progress || got > 0) {
            w->delay = 0.001;
            continue;
        }
        bool outputs_done = p->out.fd == NO_PIPE && p->err.fd == NO_PIPE;
        if (outputs_done && p->in == NO_PIPE && proc_ended(p)) {
            *result = plum_int(p->code);
            return true;
        }
        int r = wait_more(n, p, w, p->in != NO_PIPE, outputs_done);
        if (r == 0) {
            return false;
        }
        if (r < 0) {
            proc_stop(p);
            return plum_native_throw(n, PLUM_ERROR_IO,
                                     "run: '%s' didn't finish within %g seconds; it was stopped",
                                     p->name, timeout);
        }
    }
}

static const PlumNativeFunction functions[] = {
    {"start",
     "(argv: list[str], cwd: str, env: map[str, str], clear_env: bool, stdin: str, stdout: str, "
     "stderr: str) -> int",
     pr_start, "start a program; its number"},
    {"read_line", "(id: int, which: int, timeout: float) -> str?", pr_read_line,
     "the next line of stdout (1) or stderr (2), or none at the end"},
    {"read_all", "(id: int, which: int, timeout: float) -> str", pr_read_all,
     "the rest of stdout (1) or stderr (2)"},
    {"write", "(id: int, text: str, timeout: float)", pr_write, "write to its stdin"},
    {"close_input", "(id: int)", pr_close_input, "close its stdin"},
    {"wait", "(id: int, timeout: float) -> int", pr_wait, "wait for it to end; its exit code"},
    {"kill", "(id: int)", pr_kill, "stop it"},
    {"pid", "(id: int) -> int", pr_pid, "its process id"},
    {"collect", "(id: int, input: str, timeout: float) -> int", pr_collect,
     "write input, read the outputs to the end, wait; the exit code"},
};

const PlumNativeModule plum_module_process = {
    "plum.process", "running programs, for the process module (internal)",
    functions,      sizeof functions / sizeof functions[0],
    NULL,           0,
};
