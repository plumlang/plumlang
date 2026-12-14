/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* POSIX 2008 with the XSI part, which has realpath(). */
#if !defined(_WIN32) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
/* TIOCGWINSZ, the terminal's size, is BSD; -std=c11 hides it unless asked for. */
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif

#include "stdlib/platform.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <direct.h>
#include <windows.h>
#include <winsock2.h> /* before windows.h */

int plum_os_poll(PlumPollItem *items, size_t count, int timeout_ms) {
    WSAPOLLFD *fds = calloc(count > 0 ? count : 1, sizeof *fds);
    if (fds == NULL) {
        return -1;
    }
    for (size_t i = 0; i < count; i++) {
        fds[i].fd = (SOCKET)items[i].fd;
        fds[i].events = items[i].write ? POLLWRNORM : POLLRDNORM;
    }
    int n = WSAPoll(fds, (ULONG)count, timeout_ms);
    for (size_t i = 0; i < count; i++) {
        items[i].ready = n > 0 && fds[i].revents != 0;
    }
    free(fds);
    return n;
}

double plum_os_now(void) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft); /* 100 ns steps since 1601 */
    ULARGE_INTEGER t;
    t.LowPart = ft.dwLowDateTime;
    t.HighPart = ft.dwHighDateTime;
    return (double)(t.QuadPart - 116444736000000000ULL) / 1e7;
}

double plum_os_monotonic(void) {
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    return (double)now.QuadPart / (double)freq.QuadPart;
}

void plum_os_sleep(double seconds) {
    if (seconds > 0) {
        Sleep((DWORD)(seconds * 1000.0 + 0.5));
    }
}

bool plum_os_is_dir(const char *path) {
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

int plum_os_make_dir(const char *path) {
    return _mkdir(path) == 0 ? 0 : errno;
}

int plum_os_remove_dir(const char *path) {
    return _rmdir(path) == 0 ? 0 : errno;
}

PlumFileKind plum_os_file_kind(const char *path, int64_t *size) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    *size = 0;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data)) {
        return PLUM_FILE_NONE;
    }
    DWORD a = data.dwFileAttributes;
    if ((a & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return PLUM_FILE_LINK;
    }
    if ((a & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return PLUM_FILE_DIR;
    }
    *size = (int64_t)(((uint64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow);
    return (a & FILE_ATTRIBUTE_DEVICE) != 0 ? PLUM_FILE_OTHER : PLUM_FILE_REGULAR;
}

int plum_os_list_dir(const char *path, void (*add)(void *ctx, const char *name), void *ctx) {
    char pattern[MAX_PATH + 3];
    if (snprintf(pattern, sizeof pattern, "%s\\*", path) >= (int)sizeof pattern) {
        return ENAMETOOLONG;
    }
    WIN32_FIND_DATAA found;
    HANDLE h = FindFirstFileA(pattern, &found);
    if (h == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_PATH_NOT_FOUND || GetLastError() == ERROR_FILE_NOT_FOUND
                   ? ENOENT
                   : EACCES;
    }
    do {
        if (strcmp(found.cFileName, ".") != 0 && strcmp(found.cFileName, "..") != 0) {
            add(ctx, found.cFileName);
        }
    } while (FindNextFileA(h, &found));
    FindClose(h);
    return 0;
}

bool plum_os_is_link(const char *path) {
    (void)path;
    return false;
}

int plum_os_read_link(const char *path, char *buf, size_t size) {
    (void)path;
    (void)buf;
    (void)size;
    return ENOSYS;
}

int plum_os_make_link(const char *target, const char *path) {
    (void)target;
    (void)path;
    return ENOSYS;
}

int plum_os_set_executable(const char *path) {
    (void)path;
    return 0;
}

bool plum_os_is_executable(const char *path) {
    (void)path;
    return false;
}

bool plum_os_cwd(char *buf, size_t size) {
    return _getcwd(buf, (int)size) != NULL;
}

void plum_os_temp_dir(char *buf, size_t size) {
    DWORD n = GetTempPathA((DWORD)size, buf);
    if (n == 0 || n >= size) {
        snprintf(buf, size, ".");
        return;
    }
    if (n > 1 && (buf[n - 1] == '\\' || buf[n - 1] == '/')) {
        buf[n - 1] = '\0'; /* no trailing separator, as on other systems */
    }
}

const char *plum_os_name(void) {
    return "windows";
}

int plum_os_set_env(const char *name, const char *value) {
    /* the C runtime's copy and the system's both change, so getenv and
     * the programs started later see it; "" removes a variable here */
    return _putenv_s(name, value != NULL ? value : "") == 0 ? 0 : EINVAL;
}

void plum_os_each_env(void (*add)(void *ctx, const char *entry), void *ctx) {
    for (char **e = _environ; e != NULL && *e != NULL; e++) {
        add(ctx, *e);
    }
}

static HANDLE std_handle(int fd) {
    return GetStdHandle(fd == 0   ? STD_INPUT_HANDLE
                        : fd == 1 ? STD_OUTPUT_HANDLE
                                  : STD_ERROR_HANDLE);
}

bool plum_os_is_terminal(int fd) {
    DWORD mode;
    return GetConsoleMode(std_handle(fd), &mode) != 0;
}

bool plum_os_terminal_size(int *columns, int *rows) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    for (int fd = 1; fd <= 2; fd++) {
        if (GetConsoleScreenBufferInfo(std_handle(fd), &info)) {
            *columns = info.srWindow.Right - info.srWindow.Left + 1;
            *rows = info.srWindow.Bottom - info.srWindow.Top + 1;
            return *columns > 0 && *rows > 0;
        }
    }
    return false;
}

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif

bool plum_os_enable_ansi(int fd) {
    HANDLE h = std_handle(fd);
    DWORD mode;
    if (!GetConsoleMode(h, &mode)) {
        return false;
    }
    return (mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0 ||
           SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
}

bool plum_os_set_echo(bool on) {
    HANDLE h = std_handle(0);
    DWORD mode;
    if (!GetConsoleMode(h, &mode)) {
        return false;
    }
    mode = on ? mode | ENABLE_ECHO_INPUT : mode & ~(DWORD)ENABLE_ECHO_INPUT;
    return SetConsoleMode(h, mode) != 0;
}

bool plum_os_exe_path(char *buf, size_t size) {
    DWORD n = GetModuleFileNameA(NULL, buf, (DWORD)size);
    return n > 0 && n < size;
}

int plum_os_make_executable(const char *path) {
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES ? 0 : ENOENT;
}

bool plum_os_real_path(const char *path, char *buf, size_t size) {
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES &&
           _fullpath(buf, path, size) != NULL;
}

#else
#include <dirent.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h> /* _NSGetExecutablePath */
#endif

#if defined(__EMSCRIPTEN__)
/* The browser (make wasm): there are no sockets to wait on. */
int plum_os_poll(PlumPollItem *items, size_t count, int timeout_ms) {
    (void)timeout_ms;
    for (size_t i = 0; i < count; i++) {
        items[i].ready = false;
    }
    return -1;
}
#else
int plum_os_poll(PlumPollItem *items, size_t count, int timeout_ms) {
    struct pollfd *fds = calloc(count > 0 ? count : 1, sizeof *fds);
    if (fds == NULL) {
        return -1;
    }
    for (size_t i = 0; i < count; i++) {
        fds[i].fd = (int)items[i].fd;
        fds[i].events = items[i].write ? POLLOUT : POLLIN;
    }
    int n;
    do {
        n = poll(fds, (nfds_t)count, timeout_ms);
    } while (n < 0 && errno == EINTR);
    for (size_t i = 0; i < count; i++) {
        items[i].ready = n > 0 && fds[i].revents != 0; /* an error or hang-up wakes it too */
    }
    free(fds);
    return n;
}
#endif

double plum_os_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

double plum_os_monotonic(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

#if defined(__EMSCRIPTEN__)
/* The browser has no blocking sleep without Asyncify; the playground runs
 * plum in a Web Worker, so waiting on the clock blocks nothing else.
 * Sandboxed runs bound the total (PlumRunOptions.max_sleep). */
void plum_os_sleep(double seconds) {
    double until = plum_os_monotonic() + seconds;
    while (plum_os_monotonic() < until) {
        /* wait */
    }
}
#else
void plum_os_sleep(double seconds) {
    if (seconds <= 0) {
        return;
    }
    struct timespec ts;
    ts.tv_sec = (time_t)seconds;
    ts.tv_nsec = (long)((seconds - (double)ts.tv_sec) * 1e9);
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
        /* interrupted by a signal: sleep the rest */
    }
}
#endif

bool plum_os_is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

int plum_os_make_dir(const char *path) {
    return mkdir(path, 0777) == 0 ? 0 : errno;
}

int plum_os_remove_dir(const char *path) {
    return rmdir(path) == 0 ? 0 : errno;
}

PlumFileKind plum_os_file_kind(const char *path, int64_t *size) {
    struct stat st;
    *size = 0;
    if (lstat(path, &st) != 0) {
        return PLUM_FILE_NONE;
    }
    if (S_ISLNK(st.st_mode)) {
        return PLUM_FILE_LINK;
    }
    if (S_ISDIR(st.st_mode)) {
        return PLUM_FILE_DIR;
    }
    if (S_ISREG(st.st_mode)) {
        *size = (int64_t)st.st_size;
        return PLUM_FILE_REGULAR;
    }
    return PLUM_FILE_OTHER;
}

int plum_os_list_dir(const char *path, void (*add)(void *ctx, const char *name), void *ctx) {
    DIR *d = opendir(path);
    if (d == NULL) {
        return errno;
    }
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0) {
            add(ctx, e->d_name);
        }
    }
    closedir(d);
    return 0;
}

bool plum_os_is_link(const char *path) {
    struct stat st;
    return lstat(path, &st) == 0 && S_ISLNK(st.st_mode);
}

int plum_os_read_link(const char *path, char *buf, size_t size) {
    ssize_t n = readlink(path, buf, size);
    if (n < 0) {
        return errno;
    }
    if ((size_t)n >= size) {
        return ENAMETOOLONG;
    }
    buf[n] = '\0';
    return 0;
}

int plum_os_make_link(const char *target, const char *path) {
    return symlink(target, path) == 0 ? 0 : errno;
}

int plum_os_set_executable(const char *path) {
    return chmod(path, 0755) == 0 ? 0 : errno;
}

bool plum_os_is_executable(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode) && (st.st_mode & 0111) != 0;
}

bool plum_os_cwd(char *buf, size_t size) {
    return getcwd(buf, size) != NULL;
}

void plum_os_temp_dir(char *buf, size_t size) {
    const char *t = getenv("TMPDIR");
    snprintf(buf, size, "%s", t != NULL && t[0] != '\0' ? t : "/tmp");
    size_t n = strlen(buf);
    if (n > 1 && buf[n - 1] == '/') {
        buf[n - 1] = '\0';
    }
}

extern char **environ;

int plum_os_set_env(const char *name, const char *value) {
    int r = value != NULL ? setenv(name, value, 1) : unsetenv(name);
    return r == 0 ? 0 : errno;
}

void plum_os_each_env(void (*add)(void *ctx, const char *entry), void *ctx) {
    for (char **e = environ; e != NULL && *e != NULL; e++) {
        add(ctx, *e);
    }
}

const char *plum_os_name(void) {
#if defined(__APPLE__)
    return "macos";
#elif defined(__EMSCRIPTEN__)
    return "wasm";
#elif defined(__linux__)
    return "linux";
#else
    return "unix";
#endif
}

#if defined(__EMSCRIPTEN__)
/* The browser: output goes to JavaScript, never to a terminal. */
bool plum_os_is_terminal(int fd) {
    (void)fd;
    return false;
}

bool plum_os_terminal_size(int *columns, int *rows) {
    (void)columns;
    (void)rows;
    return false;
}

bool plum_os_set_echo(bool on) {
    (void)on;
    return false;
}
#else
bool plum_os_is_terminal(int fd) {
    return isatty(fd) != 0;
}

bool plum_os_terminal_size(int *columns, int *rows) {
#if defined(TIOCGWINSZ)
    for (int fd = 1; fd <= 2; fd++) {
        struct winsize ws;
        if (ioctl(fd, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
            *columns = ws.ws_col;
            *rows = ws.ws_row;
            return true;
        }
    }
#else
    (void)columns;
    (void)rows;
#endif
    return false;
}

bool plum_os_set_echo(bool on) {
    struct termios t;
    if (tcgetattr(0, &t) != 0) {
        return false;
    }
    t.c_lflag = on ? t.c_lflag | (tcflag_t)ECHO : t.c_lflag & ~(tcflag_t)ECHO;
    return tcsetattr(0, TCSAFLUSH, &t) == 0;
}
#endif

bool plum_os_enable_ansi(int fd) {
    (void)fd;
    return true;
}

int plum_os_make_executable(const char *path) {
    return chmod(path, 0755) == 0 ? 0 : errno;
}

bool plum_os_real_path(const char *path, char *buf, size_t size) {
    char *real = realpath(path, NULL);
    bool ok = real != NULL && strlen(real) < size;
    if (ok) {
        memcpy(buf, real, strlen(real) + 1);
    }
    free(real);
    return ok;
}

bool plum_os_exe_path(char *buf, size_t size) {
#if defined(__linux__)
    ssize_t n = readlink("/proc/self/exe", buf, size - 1);
    if (n <= 0 || (size_t)n >= size - 1) {
        return false;
    }
    buf[n] = '\0';
    return true;
#elif defined(__APPLE__)
    char raw[4096];
    uint32_t len = sizeof raw;
    return _NSGetExecutablePath(raw, &len) == 0 && plum_os_real_path(raw, buf, size);
#else
    (void)buf;
    (void)size;
    return false; /* the BSDs and the browser: unknown */
#endif
}
#endif

/* ------------------------------------------------------------------ */
/* The poller                                                          */
/* ------------------------------------------------------------------ */

#if defined(__linux__)
#include <sys/epoll.h>

struct PlumPoller {
    int ep;
    size_t armed;
};

PlumPoller *plum_poller_new(void) {
    PlumPoller *p = calloc(1, sizeof *p);
    if (p != NULL) {
        p->ep = epoll_create1(EPOLL_CLOEXEC);
    }
    return p;
}

void plum_poller_free(PlumPoller *p) {
    if (p != NULL) {
        close(p->ep);
        free(p);
    }
}

void plum_poller_arm(PlumPoller *p, intptr_t fd, bool write, void *who) {
    struct epoll_event ev;
    memset(&ev, 0, sizeof ev);
    ev.events = (write ? EPOLLOUT : EPOLLIN) | EPOLLONESHOT;
    ev.data.ptr = who;
    if (epoll_ctl(p->ep, EPOLL_CTL_MOD, (int)fd, &ev) != 0) {
        epoll_ctl(p->ep, EPOLL_CTL_ADD, (int)fd, &ev);
    }
    p->armed++;
}

void plum_poller_disarm(PlumPoller *p, intptr_t fd, bool write) {
    (void)write;
    epoll_ctl(p->ep, EPOLL_CTL_DEL, (int)fd, NULL);
    p->armed--;
}

size_t plum_poller_armed(const PlumPoller *p) {
    return p->armed;
}

int plum_poller_wait(PlumPoller *p, int timeout_ms, void **ready, int max) {
    struct epoll_event events[256];
    int n;
    do {
        n = epoll_wait(p->ep, events, max < 256 ? max : 256, timeout_ms);
    } while (n < 0 && errno == EINTR);
    for (int i = 0; i < n; i++) {
        ready[i] = events[i].data.ptr; /* one-shot: it is disarmed now */
    }
    if (n > 0) {
        p->armed -= (size_t)n;
    }
    return n < 0 ? 0 : n;
}

#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
#include <sys/event.h>

struct PlumPoller {
    int kq;
    size_t armed;
};

PlumPoller *plum_poller_new(void) {
    PlumPoller *p = calloc(1, sizeof *p);
    if (p != NULL) {
        p->kq = kqueue();
    }
    return p;
}

void plum_poller_free(PlumPoller *p) {
    if (p != NULL) {
        close(p->kq);
        free(p);
    }
}

void plum_poller_arm(PlumPoller *p, intptr_t fd, bool write, void *who) {
    struct kevent ev;
    EV_SET(&ev, (uintptr_t)fd, write ? EVFILT_WRITE : EVFILT_READ, EV_ADD | EV_ONESHOT, 0, 0, who);
    kevent(p->kq, &ev, 1, NULL, 0, NULL);
    p->armed++;
}

void plum_poller_disarm(PlumPoller *p, intptr_t fd, bool write) {
    struct kevent ev;
    EV_SET(&ev, (uintptr_t)fd, write ? EVFILT_WRITE : EVFILT_READ, EV_DELETE, 0, 0, NULL);
    kevent(p->kq, &ev, 1, NULL, 0, NULL);
    p->armed--;
}

size_t plum_poller_armed(const PlumPoller *p) {
    return p->armed;
}

int plum_poller_wait(PlumPoller *p, int timeout_ms, void **ready, int max) {
    struct kevent events[256];
    struct timespec ts;
    ts.tv_sec = timeout_ms / 1000;
    ts.tv_nsec = (long)(timeout_ms % 1000) * 1000000L;
    int n;
    do {
        n = kevent(p->kq, NULL, 0, events, max < 256 ? max : 256, timeout_ms < 0 ? NULL : &ts);
    } while (n < 0 && errno == EINTR);
    for (int i = 0; i < n; i++) {
        ready[i] = events[i].udata;
    }
    if (n > 0) {
        p->armed -= (size_t)n;
    }
    return n < 0 ? 0 : n;
}

#elif defined(__EMSCRIPTEN__)
/* The browser (make wasm): no sockets, so nothing is ever armed; tasks
 * still wait on timers (wait_for_events in vm.c sleeps for those). */
struct PlumPoller {
    size_t armed;
};

PlumPoller *plum_poller_new(void) {
    return calloc(1, sizeof(PlumPoller));
}

void plum_poller_free(PlumPoller *p) {
    free(p);
}

void plum_poller_arm(PlumPoller *p, intptr_t fd, bool write, void *who) {
    (void)p;
    (void)fd;
    (void)write;
    (void)who;
}

void plum_poller_disarm(PlumPoller *p, intptr_t fd, bool write) {
    (void)p;
    (void)fd;
    (void)write;
}

size_t plum_poller_armed(const PlumPoller *p) {
    return p->armed;
}

int plum_poller_wait(PlumPoller *p, int timeout_ms, void **ready, int max) {
    (void)p;
    (void)ready;
    (void)max;
    if (timeout_ms > 0) {
        plum_os_sleep(timeout_ms / 1000.0);
    }
    return 0;
}

#else
/* Elsewhere (Windows): poll over the armed sockets. */
typedef struct Armed {
    intptr_t fd;
    bool write;
    void *who;
} Armed;

struct PlumPoller {
    Armed *items;
    size_t len;
    size_t cap;
};

PlumPoller *plum_poller_new(void) {
    return calloc(1, sizeof(PlumPoller));
}

void plum_poller_free(PlumPoller *p) {
    if (p != NULL) {
        free(p->items);
        free(p);
    }
}

void plum_poller_arm(PlumPoller *p, intptr_t fd, bool write, void *who) {
    if (p->len == p->cap) {
        size_t cap = p->cap < 16 ? 16 : p->cap * 2;
        Armed *grown = realloc(p->items, cap * sizeof *grown);
        if (grown == NULL) {
            return;
        }
        p->items = grown;
        p->cap = cap;
    }
    p->items[p->len++] = (Armed){fd, write, who};
}

void plum_poller_disarm(PlumPoller *p, intptr_t fd, bool write) {
    for (size_t i = 0; i < p->len; i++) {
        if (p->items[i].fd == fd && p->items[i].write == write) {
            p->items[i] = p->items[--p->len];
            return;
        }
    }
}

size_t plum_poller_armed(const PlumPoller *p) {
    return p->len;
}

int plum_poller_wait(PlumPoller *p, int timeout_ms, void **ready, int max) {
    PlumPollItem *items = calloc(p->len > 0 ? p->len : 1, sizeof *items);
    if (items == NULL) {
        return 0;
    }
    for (size_t i = 0; i < p->len; i++) {
        items[i] = (PlumPollItem){p->items[i].fd, p->items[i].write, false};
    }
    int got = 0;
    if (plum_os_poll(items, p->len, timeout_ms) > 0) {
        size_t keep = 0;
        for (size_t i = 0; i < p->len; i++) {
            if (items[i].ready && got < max) {
                ready[got++] = p->items[i].who; /* woken once: no longer armed */
            } else {
                p->items[keep++] = p->items[i];
            }
        }
        p->len = keep;
    }
    free(items);
    return got;
}
#endif

/* ------------------------------------------------------------------ */
/* Shared libraries, for foreign functions (docs/ffi.md)               */
/* ------------------------------------------------------------------ */

#if defined(_WIN32)
const char *plum_os_library_suffix(void) {
    return ".dll";
}

/* The system's text for error `code`, without its line break. */
static void library_error(DWORD code, char *why, size_t size) {
    DWORD n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code,
                             0, why, (DWORD)size, NULL);
    while (n > 0 &&
           (why[n - 1] == '\n' || why[n - 1] == '\r' || why[n - 1] == ' ' || why[n - 1] == '.')) {
        why[--n] = '\0';
    }
    if (n == 0) {
        snprintf(why, size, "Windows error %lu", (unsigned long)code);
    }
}

void *plum_os_library_open(const char *path, char *why, size_t size) {
    /* UTF-8 to UTF-16, with '\\' for '/' (LoadLibrary wants backslashes) */
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    wchar_t *wide = n > 0 ? calloc((size_t)n, sizeof *wide) : NULL;
    if (wide == NULL ||
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, n) <= 0) {
        free(wide);
        snprintf(why, size, "the name isn't valid UTF-8");
        return NULL;
    }
    bool has_dir = false;
    for (int i = 0; wide[i] != 0; i++) {
        if (wide[i] == L'/') {
            wide[i] = L'\\';
        }
        has_dir = has_dir || wide[i] == L'\\' || wide[i] == L':';
    }
    HMODULE lib = NULL;
    if (has_dir) {
        /* A path: made absolute, and the library's own folder searched for
         * the libraries it needs. */
        wchar_t full[MAX_PATH * 4];
        DWORD len = GetFullPathNameW(wide, (DWORD)(sizeof full / sizeof full[0]), full, NULL);
        if (len > 0 && len < sizeof full / sizeof full[0]) {
            lib = LoadLibraryExW(full, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
        } else {
            lib = LoadLibraryW(wide);
        }
    } else {
        lib = LoadLibraryW(wide); /* a name: the system's search */
    }
    DWORD err = GetLastError();
    free(wide);
    if (lib == NULL) {
        library_error(err, why, size);
    }
    return (void *)lib;
}

PlumOsFunction plum_os_library_symbol(void *lib, const char *name) {
    return (PlumOsFunction)GetProcAddress((HMODULE)lib, name);
}

void plum_os_library_close(void *lib) {
    FreeLibrary((HMODULE)lib);
}

#elif defined(__EMSCRIPTEN__)
/* The browser (make wasm): no C libraries to load. */
const char *plum_os_library_suffix(void) {
    return ".so";
}

void *plum_os_library_open(const char *path, char *why, size_t size) {
    (void)path;
    snprintf(why, size, "C libraries can't be loaded in the browser");
    return NULL;
}

PlumOsFunction plum_os_library_symbol(void *lib, const char *name) {
    (void)lib;
    (void)name;
    return NULL;
}

void plum_os_library_close(void *lib) {
    (void)lib;
}

#else
#include <dlfcn.h>

const char *plum_os_library_suffix(void) {
#if defined(__APPLE__)
    return ".dylib";
#else
    return ".so";
#endif
}

void *plum_os_library_open(const char *path, char *why, size_t size) {
    dlerror(); /* clear an earlier error */
    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (lib == NULL) {
        const char *e = dlerror();
        snprintf(why, size, "%s", e != NULL ? e : "the system gave no reason");
    }
    return lib;
}

/* POSIX has dlsym give functions as data pointers of the same size. */
_Static_assert(sizeof(PlumOsFunction) == sizeof(void *), "function pointers fit in void *");

PlumOsFunction plum_os_library_symbol(void *lib, const char *name) {
    void *sym = dlsym(lib, name);
    PlumOsFunction fn = NULL;
    if (sym != NULL) {
        memcpy(&fn, &sym, sizeof fn);
    }
    return fn;
}

void plum_os_library_close(void *lib) {
    dlclose(lib);
}
#endif
