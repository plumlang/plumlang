/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The few things the standard library needs from the operating system
 * beyond standard C: sleeping, a steady clock, directories. One file
 * holds the POSIX and the Windows versions.
 */
#ifndef PLUM_STDLIB_PLATFORM_H
#define PLUM_STDLIB_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Seconds since 1970-01-01 00:00 UTC, with a fraction. */
double plum_os_now(void);

/* Seconds on a clock that only goes forward (not the time of day). */
double plum_os_monotonic(void);

void plum_os_sleep(double seconds);

bool plum_os_is_dir(const char *path);

/* 0, or an errno-style code for strerror. */
int plum_os_make_dir(const char *path);
int plum_os_remove_dir(const char *path);

/* What is at a path, without following a symbolic link there. */
typedef enum PlumFileKind {
    PLUM_FILE_NONE, /* nothing, or it can't be looked at */
    PLUM_FILE_REGULAR,
    PLUM_FILE_DIR,
    PLUM_FILE_LINK,  /* a symbolic link (on Windows, any reparse point) */
    PLUM_FILE_OTHER, /* a device, a pipe, a socket */
} PlumFileKind;

/* The kind of thing at `path`, and its size in bytes (0 for a directory). */
PlumFileKind plum_os_file_kind(const char *path, int64_t *size);

/*
 * The names in a directory (without "." and ".."), each passed to `add`.
 * Returns 0 or an errno-style code.
 */
int plum_os_list_dir(const char *path, void (*add)(void *ctx, const char *name), void *ctx);

/*
 * Links and modes, for archives. Is `path` a symbolic link (not followed)?
 * Its target into `buf` (0, or an errno-style code); make one; make a file
 * executable (rwxr-xr-x); is it executable? On Windows there are no links
 * here (is_link is false, the others give ENOSYS) and modes do nothing.
 */
bool plum_os_is_link(const char *path);
int plum_os_read_link(const char *path, char *buf, size_t size);
int plum_os_make_link(const char *target, const char *path);
int plum_os_set_executable(const char *path);
bool plum_os_is_executable(const char *path);

/* The working directory into `buf`; false if it doesn't fit. */
bool plum_os_cwd(char *buf, size_t size);

/* A directory for temporary files, into `buf`. */
void plum_os_temp_dir(char *buf, size_t size);

/* Waiting on sockets: is each ready to read (or write)? */
typedef struct PlumPollItem {
    intptr_t fd;
    bool write;
    bool ready; /* set by plum_os_poll, also on an error or hang-up */
} PlumPollItem;

/* Wait until one is ready or `timeout_ms` passes (-1: no limit). Returns
 * how many are ready, or -1 on an error. */
int plum_os_poll(PlumPollItem *items, size_t count, int timeout_ms);

/*
 * A poller: sockets armed to wake their waiter once, when ready. epoll on
 * Linux, kqueue on macOS and the BSDs, poll (WSAPoll on Windows) over the
 * armed sockets elsewhere. `who` is handed back when the socket is ready.
 */
typedef struct PlumPoller PlumPoller;

PlumPoller *plum_poller_new(void);
void plum_poller_free(PlumPoller *p);
/* Wake `who` once when `fd` can be read (or written). */
void plum_poller_arm(PlumPoller *p, intptr_t fd, bool write, void *who);
/* Stop waiting for `fd` (its waiter was woken some other way). */
void plum_poller_disarm(PlumPoller *p, intptr_t fd, bool write);
/* How many sockets are armed. */
size_t plum_poller_armed(const PlumPoller *p);
/* Wait up to `timeout_ms` (-1: no limit); the waiters of ready sockets go
 * into `ready` (at most `max`). Returns how many. */
int plum_poller_wait(PlumPoller *p, int timeout_ms, void **ready, int max);

/*
 * Set an environment variable of this process (and the programs it
 * starts), or remove it with `value` NULL. 0, or an errno-style code.
 */
int plum_os_set_env(const char *name, const char *value);

/* Each variable of the environment as "NAME=value", passed to `add`. */
void plum_os_each_env(void (*add)(void *ctx, const char *entry), void *ctx);

/* The terminal. `fd` is 0 for standard input, 1 for output, 2 for error. */

/* Is it a terminal (a console on Windows), not a pipe, a file or NUL? */
bool plum_os_is_terminal(int fd);

/* The size of the terminal on standard output (else error) in columns and
 * rows; false if neither is one. */
bool plum_os_terminal_size(int *columns, int *rows);

/* Make the console understand ANSI escape sequences (Windows 10 and
 * later; elsewhere terminals do already). False if it can't. */
bool plum_os_enable_ansi(int fd);

/* Show what is typed on standard input, or not (for passwords); false if
 * it isn't a terminal. */
bool plum_os_set_echo(bool on);

/* The path of the running program into `buf`; false if the system won't
 * say (or it doesn't fit). */
bool plum_os_exe_path(char *buf, size_t size);

/* `path` made absolute, with symbolic links resolved where the system
 * does that, into `buf`; false if it can't be (it doesn't exist). */
bool plum_os_real_path(const char *path, char *buf, size_t size);

/* Let everyone read and run the file at `path`, and its owner write it
 * (0755); 0 or an errno-style code. Nothing to do on Windows. */
int plum_os_make_executable(const char *path);

/*
 * Shared libraries, for foreign functions (docs/ffi.md): dlopen and
 * dlsym, LoadLibrary and GetProcAddress. A function is found as this
 * type, and cast to its real one to be called.
 */
typedef void (*PlumOsFunction)(void);

/* The ending of a library's file name here: ".so", ".dylib" or ".dll". */
const char *plum_os_library_suffix(void);

/* Load the library at `path` (or found by the system's search, for a bare
 * name). NULL if it can't be, with the system's reason in `why`. */
void *plum_os_library_open(const char *path, char *why, size_t size);

/* The function `name` in a library, or NULL. */
PlumOsFunction plum_os_library_symbol(void *lib, const char *name);

void plum_os_library_close(void *lib);

/* "linux", "macos", "windows", "unix", or "wasm" (the browser). */
const char *plum_os_name(void);

#endif /* PLUM_STDLIB_PLATFORM_H */
