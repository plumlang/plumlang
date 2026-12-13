/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The terminal module: colours and styles, the terminal's size, prompts,
 * and a progress bar and spinner, for good-looking command-line tools.
 *
 * Colour is used only where it can be seen: when standard output is a
 * terminal, NO_COLOR isn't set and TERM isn't "dumb" (FORCE_COLOR, or
 * set_color, decides otherwise). Otherwise the style functions give the
 * text unchanged, and the progress bar and spinner draw nothing, so
 * output piped to a file or another program stays plain. On Windows the
 * console is switched to understand ANSI sequences first (Windows 10 and
 * later); an older console gets no colour. The operating system's side is
 * in platform.c.
 */
#include "stdlib/native.h"

#include "stdlib/platform.h"
#include "util/alloc.h"
#include "util/array.h"

#include <stdlib.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

typedef PLUM_ARRAY(char) Buf;

static void put(Buf *b, const char *s, size_t len) {
    plum_array_reserve(b, len);
    memcpy(b->items + b->len, s, len);
    b->len += len;
}

static void puts_(Buf *b, const char *s) {
    put(b, s, strlen(s));
}

static PlumValue buf_value(Buf *b) {
    PlumValue v = plum_str_value(b->items != NULL ? b->items : "", b->len);
    plum_array_free(b);
    return v;
}

/* ---- Streams and whether to colour ------------------------------- */

/* 0, 1 or 2 for "stdin", "stdout" or "stderr"; -1 (having thrown) else. */
static int stream_of(PlumNative *n, const char *fn, PlumValue v) {
    const char *s = plum_is_none(v) ? "stdout" : plum_as_string(v)->chars;
    int fd = strcmp(s, "stdin") == 0    ? 0
             : strcmp(s, "stdout") == 0 ? 1
             : strcmp(s, "stderr") == 0 ? 2
                                        : -1;
    if (fd < 0) {
        plum_native_throw(
            n, PLUM_ERROR_VALUE,
            "terminal.%s: '%s' is not a stream; use \"stdin\", \"stdout\" or \"stderr\"", fn, s);
    }
    return fd;
}

static const char color_key = 0;

/* set_color's choice: 0 none (decide), 1 on, 2 off. */
static int *color_choice(PlumNative *n) {
    void **slot = plum_native_program_data(n, &color_key, plum_free);
    if (*slot == NULL) {
        *slot = plum_alloc_zeroed(1, sizeof(int));
    }
    return *slot;
}

static bool env_set(const char *name) {
    const char *v = getenv(name);
    return v != NULL && v[0] != '\0';
}

static bool use_color(PlumNative *n, int fd) {
    int choice = *color_choice(n);
    if (choice != 0) {
        return choice == 1;
    }
    const char *force = getenv("FORCE_COLOR");
    if (force != NULL && force[0] != '\0' && strcmp(force, "0") != 0) {
        return true;
    }
    if (env_set("NO_COLOR")) {
        return false;
    }
    const char *term = getenv("TERM");
    if (term != NULL && strcmp(term, "dumb") == 0) {
        return false;
    }
    return plum_os_is_terminal(fd) && plum_os_enable_ansi(fd);
}

/* Draw on standard error only when it is a terminal that understands the
 * sequences: a bar redrawn in place makes no sense in a file. */
static bool can_draw(void) {
    return plum_os_is_terminal(2) && plum_os_enable_ansi(2);
}

static bool t_is_tty(ARGS) {
    int fd = stream_of(n, "is_tty", argc > 0 ? args[0] : plum_none());
    if (fd < 0) {
        return false;
    }
    *result = plum_bool(plum_os_is_terminal(fd));
    return true;
}

static bool t_color_enabled(ARGS) {
    int fd = stream_of(n, "color_enabled", argc > 0 ? args[0] : plum_none());
    if (fd < 0) {
        return false;
    }
    *result = plum_bool(use_color(n, fd));
    return true;
}

static bool t_set_color(ARGS) {
    (void)argc;
    *color_choice(n) = plum_as_bool(args[0]) ? 1 : 2;
    *result = plum_none();
    return true;
}

static bool t_size(ARGS) {
    (void)args;
    (void)argc;
    (void)n;
    int columns = 0, rows = 0;
    if (!plum_os_terminal_size(&columns, &rows)) {
        /* not a terminal: what the shell says, else the classic 80 x 24 */
        const char *c = getenv("COLUMNS"), *r = getenv("LINES");
        columns = c != NULL ? atoi(c) : 0;
        rows = r != NULL ? atoi(r) : 0;
        columns = columns > 0 ? columns : 80;
        rows = rows > 0 ? rows : 24;
    }
    PlumTuple *t = plum_tuple_new(2);
    t->items[0] = plum_int(columns);
    t->items[1] = plum_int(rows);
    *result = plum_obj(&t->obj);
    return true;
}

/* ---- Colours and styles ------------------------------------------ */

static const char *const color_names[] = {"black", "red",     "green", "yellow",
                                          "blue",  "magenta", "cyan",  "white"};

/* The SGR number of colour `name` (30-37, 90-97; +10 for a background),
 * or -1. */
static int color_code(const char *name, bool background) {
    int base = background ? 40 : 30;
    if (strcmp(name, "gray") == 0 || strcmp(name, "grey") == 0) {
        return base + 60;
    }
    bool bright = strncmp(name, "bright_", 7) == 0;
    const char *plain = bright ? name + 7 : name;
    for (int i = 0; i < 8; i++) {
        if (strcmp(plain, color_names[i]) == 0) {
            return base + i + (bright ? 60 : 0);
        }
    }
    return -1;
}

static bool bad_color(PlumNative *n, const char *fn, const char *name) {
    return plum_native_throw(n, PLUM_ERROR_VALUE,
                             "terminal.%s: '%s' is not a colour; use black, red, green, yellow, "
                             "blue, magenta, cyan, white or gray, or bright_ and one of the first "
                             "eight",
                             fn, name);
}

/* `text` with the SGR codes in front and a reset after, or unchanged
 * when colour is off or there are no codes. */
static PlumValue styled(PlumNative *n, PlumValue text, const int *codes, size_t count) {
    if (count == 0 || plum_as_string(text)->len == 0 || !use_color(n, 1)) {
        return plum_retain(text);
    }
    const PlumString *s = plum_as_string(text);
    Buf b = {0};
    puts_(&b, "\x1b[");
    for (size_t i = 0; i < count; i++) {
        char num[8];
        snprintf(num, sizeof num, i == 0 ? "%d" : ";%d", codes[i]);
        puts_(&b, num);
    }
    puts_(&b, "m");
    put(&b, s->chars, s->len);
    puts_(&b, "\x1b[0m");
    return buf_value(&b);
}

static bool t_style(ARGS) {
    int codes[8];
    size_t count = 0;
    static const int flags[] = {1, 2, 3, 4}; /* bold, dim, italic, underline */
    for (int i = 0; i < 4; i++) {
        if (argc > 3 + i && !plum_is_none(args[3 + i]) && plum_as_bool(args[3 + i])) {
            codes[count++] = flags[i];
        }
    }
    for (int k = 1; k <= 2; k++) {
        if (argc > k && !plum_is_none(args[k]) && plum_as_string(args[k])->len > 0) {
            const char *name = plum_as_string(args[k])->chars;
            int code = color_code(name, k == 2);
            if (code < 0) {
                return bad_color(n, "style", name);
            }
            codes[count++] = code;
        }
    }
    *result = styled(n, args[0], codes, count);
    return true;
}

static bool t_color(ARGS) {
    (void)argc;
    const char *name = plum_as_string(args[1])->chars;
    int code = color_code(name, false);
    if (code < 0) {
        return bad_color(n, "color", name);
    }
    *result = styled(n, args[0], &code, 1);
    return true;
}

static bool t_background(ARGS) {
    (void)argc;
    const char *name = plum_as_string(args[1])->chars;
    int code = color_code(name, true);
    if (code < 0) {
        return bad_color(n, "background", name);
    }
    *result = styled(n, args[0], &code, 1);
    return true;
}

#define SGR1(fname, code)                    \
    static bool fname(ARGS) {                \
        (void)argc;                          \
        static const int c = code;           \
        *result = styled(n, args[0], &c, 1); \
        return true;                         \
    }

SGR1(t_bold, 1)
SGR1(t_dim, 2)
SGR1(t_italic, 3)
SGR1(t_underline, 4)

/* The text without its escape sequences: CSI (ESC [ ... final byte) and
 * OSC (ESC ] ... BEL or ESC \), and any other ESC and the byte after it. */
static bool t_strip(ARGS) {
    (void)n;
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    Buf b = {0};
    size_t i = 0;
    while (i < s->len) {
        unsigned char c = (unsigned char)s->chars[i];
        if (c != 0x1b) {
            plum_array_push(&b, (char)c);
            i++;
            continue;
        }
        i++;
        if (i < s->len && s->chars[i] == '[') {
            i++;
            while (i < s->len &&
                   !((unsigned char)s->chars[i] >= 0x40 && (unsigned char)s->chars[i] <= 0x7e)) {
                i++;
            }
            i++;
        } else if (i < s->len && s->chars[i] == ']') {
            while (i < s->len && s->chars[i] != '\a' &&
                   !(s->chars[i] == 0x1b && i + 1 < s->len && s->chars[i + 1] == '\\')) {
                i++;
            }
            i += i < s->len && s->chars[i] == 0x1b ? 2 : 1;
        } else {
            i++;
        }
    }
    *result = buf_value(&b);
    return true;
}

/* ---- Prompts ------------------------------------------------------ */

static void write_out(PlumNative *n, const char *s, size_t len) {
    FILE *out = plum_native_out(n);
    fwrite(s, 1, len, out);
    fflush(out);
}

/* A line of standard input without its line break into `line`; false at
 * the end of input. */
static bool read_line(PlumNative *n, Buf *line) {
    fflush(plum_native_out(n));
    line->len = 0;
    int ch;
    bool any = false;
    while ((ch = getchar()) != EOF) {
        any = true;
        if (ch == '\n') {
            break;
        }
        plum_array_push(line, (char)ch);
    }
    if (line->len > 0 && line->items[line->len - 1] == '\r') {
        line->len--;
    }
    plum_array_push(line, '\0');
    line->len--;
    return any;
}

/* The answer trimmed and in small letters, in place. */
static char *answer_of(Buf *line) {
    char *s = line->items;
    size_t len = line->len;
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t')) {
        len--;
    }
    s[len] = '\0';
    while (*s == ' ' || *s == '\t') {
        s++;
    }
    for (char *p = s; *p != '\0'; p++) {
        if (*p >= 'A' && *p <= 'Z') {
            *p = (char)(*p - 'A' + 'a');
        }
    }
    return s;
}

static bool t_confirm(ARGS) {
    const PlumString *q = plum_as_string(args[0]);
    bool dflt = argc > 1 && !plum_is_none(args[1]) && plum_as_bool(args[1]);
    Buf line = {0};
    for (;;) {
        write_out(n, q->chars, q->len);
        const char *hint = dflt ? " [Y/n] " : " [y/N] ";
        write_out(n, hint, strlen(hint));
        if (!read_line(n, &line)) {
            write_out(n, "\n", 1); /* the end of input: the default */
            *result = plum_bool(dflt);
            break;
        }
        const char *a = answer_of(&line);
        if (a[0] == '\0') {
            *result = plum_bool(dflt);
            break;
        }
        if (strcmp(a, "y") == 0 || strcmp(a, "yes") == 0) {
            *result = plum_bool(true);
            break;
        }
        if (strcmp(a, "n") == 0 || strcmp(a, "no") == 0) {
            *result = plum_bool(false);
            break;
        }
        static const char again[] = "Please answer y or n.\n";
        write_out(n, again, sizeof again - 1);
    }
    plum_array_free(&line);
    return true;
}

static bool t_choose(ARGS) {
    const PlumString *q = plum_as_string(args[0]);
    const PlumList *options = plum_as_list(args[1]);
    int64_t dflt = argc > 2 && !plum_is_none(args[2]) ? plum_as_int(args[2]) : 1;
    if (options->len == 0) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "terminal.choose: there are no options");
    }
    if (dflt < 1 || (uint64_t)dflt > options->len) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "terminal.choose: the default %lld is not an option's number, 1 "
                                 "to %zu",
                                 (long long)dflt, options->len);
    }
    write_out(n, q->chars, q->len);
    write_out(n, "\n", 1);
    for (size_t i = 0; i < options->len; i++) {
        const PlumString *o = plum_as_string(options->items[i]);
        char num[32];
        int k = snprintf(num, sizeof num, "  %zu) ", i + 1);
        write_out(n, num, (size_t)k);
        write_out(n, o->chars, o->len);
        write_out(n, "\n", 1);
    }
    char prompt[64];
    int plen =
        snprintf(prompt, sizeof prompt, "Choose 1-%zu [%lld]: ", options->len, (long long)dflt);
    Buf line = {0};
    int64_t chosen = 0;
    while (chosen == 0) {
        write_out(n, prompt, (size_t)plen);
        if (!read_line(n, &line)) {
            write_out(n, "\n", 1);
            chosen = dflt;
            break;
        }
        const char *a = answer_of(&line);
        if (a[0] == '\0') {
            chosen = dflt;
            break;
        }
        char *end = NULL;
        long long v = strtoll(a, &end, 10);
        if (end != a && *end == '\0' && v >= 1 && (unsigned long long)v <= options->len) {
            chosen = v;
            break;
        }
        /* or an option's text, in any case */
        for (size_t i = 0; i < options->len && chosen == 0; i++) {
            const PlumString *o = plum_as_string(options->items[i]);
            if (strlen(a) == o->len) {
                bool same = true;
                for (size_t k = 0; k < o->len && same; k++) {
                    char c = o->chars[k];
                    c = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
                    same = c == a[k];
                }
                chosen = same ? (int64_t)i + 1 : 0;
            }
        }
        if (chosen == 0) {
            char msg[96];
            int m =
                snprintf(msg, sizeof msg, "Please give a number from 1 to %zu.\n", options->len);
            write_out(n, msg, (size_t)m);
        }
    }
    plum_array_free(&line);
    *result = plum_retain(options->items[chosen - 1]);
    return true;
}

static bool t_password(ARGS) {
    const PlumString *p = argc > 0 && !plum_is_none(args[0]) ? plum_as_string(args[0]) : NULL;
    if (p != NULL) {
        write_out(n, p->chars, p->len);
    } else {
        write_out(n, "Password: ", 10);
    }
    bool hidden = plum_os_set_echo(false);
    Buf line = {0};
    bool got = read_line(n, &line);
    if (hidden) {
        plum_os_set_echo(true);
    }
    if (hidden || !got) {
        write_out(n, "\n", 1); /* the Enter that wasn't echoed */
    }
    *result = got ? plum_str_value(line.items, line.len) : plum_none();
    plum_array_free(&line);
    return true;
}

/* ---- Progress ----------------------------------------------------- */

static void write_err(PlumNative *n, const Buf *b) {
    fflush(plum_native_out(n));
    FILE *err = plum_native_err(n);
    fwrite(b->items, 1, b->len, err);
    fflush(err);
}

static bool t_progress(ARGS) {
    int64_t done = plum_as_int(args[0]), total = plum_as_int(args[1]);
    const PlumString *label = argc > 2 && !plum_is_none(args[2]) ? plum_as_string(args[2]) : NULL;
    int64_t width = argc > 3 && !plum_is_none(args[3]) ? plum_as_int(args[3]) : 30;
    if (total <= 0 || done < 0 || done > total) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "terminal.progress: %lld of %lld; give 0 to total, and a total "
                                 "above 0",
                                 (long long)done, (long long)total);
    }
    if (width < 1 || width > 1000) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "terminal.progress: the width %lld is not 1 to 1000",
                                 (long long)width);
    }
    int percent = (int)((double)done / (double)total * 100.0);
    Buf b = {0};
    char num[96];
    bool finished = done == total;
    if (can_draw()) {
        puts_(&b, "\r\x1b[2K");
        if (label != NULL && label->len > 0) {
            put(&b, label->chars, label->len);
            puts_(&b, " ");
        }
        int64_t filled = (int64_t)((double)done / (double)total * (double)width);
        puts_(&b, "[");
        for (int64_t i = 0; i < width; i++) {
            puts_(&b, i < filled ? "#" : "-");
        }
        snprintf(num, sizeof num, "] %3d%% (%lld/%lld)", percent, (long long)done,
                 (long long)total);
        puts_(&b, num);
        if (finished) {
            puts_(&b, "\n");
        }
    } else if (finished) {
        /* not a terminal: one line, when it is finished */
        if (label != NULL && label->len > 0) {
            put(&b, label->chars, label->len);
            puts_(&b, " ");
        }
        snprintf(num, sizeof num, "%lld/%lld done\n", (long long)done, (long long)total);
        puts_(&b, num);
    }
    if (b.len > 0) {
        write_err(n, &b);
    }
    plum_array_free(&b);
    *result = plum_none();
    return true;
}

static bool t_spinner(ARGS) {
    int64_t step = plum_as_int(args[0]);
    const PlumString *label = argc > 1 && !plum_is_none(args[1]) ? plum_as_string(args[1]) : NULL;
    if (can_draw()) {
        static const char frames[] = "|/-\\";
        Buf b = {0};
        puts_(&b, "\r\x1b[2K");
        plum_array_push(&b, frames[(uint64_t)step % 4]);
        if (label != NULL && label->len > 0) {
            puts_(&b, " ");
            put(&b, label->chars, label->len);
        }
        write_err(n, &b);
        plum_array_free(&b);
    }
    *result = plum_none();
    return true;
}

static bool t_clear_line(ARGS) {
    (void)args;
    (void)argc;
    if (can_draw()) {
        Buf b = {0};
        puts_(&b, "\r\x1b[2K");
        write_err(n, &b);
        plum_array_free(&b);
    }
    *result = plum_none();
    return true;
}

static const PlumNativeFunction functions[] = {
    {"is_tty", "(stream: str = \"stdout\") -> bool", t_is_tty,
     "is the stream (\"stdin\", \"stdout\" or \"stderr\") a terminal, not a file or a pipe?"},
    {"size", "() -> (int, int)", t_size,
     "the terminal's columns and rows; else COLUMNS and LINES, else (80, 24)"},
    {"color_enabled", "(stream: str = \"stdout\") -> bool", t_color_enabled,
     "do the style functions colour: a terminal, without NO_COLOR, or as set_color said"},
    {"set_color", "(on: bool)", t_set_color,
     "colour always or never from now on, whatever the stream and the environment"},
    {"color", "(text: str, name: str) -> str", t_color,
     "the text in a colour: red, green, ..., gray or bright_red, ...; unchanged without colour"},
    {"background", "(text: str, name: str) -> str", t_background,
     "the text on a background colour"},
    {"bold", "(text: str) -> str", t_bold, "the text in bold"},
    {"dim", "(text: str) -> str", t_dim, "the text faint"},
    {"italic", "(text: str) -> str", t_italic, "the text in italics (where the terminal can)"},
    {"underline", "(text: str) -> str", t_underline, "the text underlined"},
    {"style",
     "(text: str, color: str = \"\", background: str = \"\", bold: bool = bad, dim: bool = bad, "
     "italic: bool = bad, underline: bool = bad) -> str",
     t_style, "the text with any of the colours and styles at once"},
    {"strip", "(text: str) -> str", t_strip,
     "the text without its escape sequences (colours, styles, cursor moves)"},
    {"confirm", "(question: str, default: bool = bad) -> bool", t_confirm,
     "ask a yes or no question; Enter or the end of input gives the default"},
    {"choose", "(question: str, options: list[str], default: int = 1) -> str", t_choose,
     "list the options by number and give the one picked; Enter or the end of input gives the "
     "default"},
    {"password", "(prompt: str = \"Password: \") -> str?", t_password,
     "read a line without showing what is typed; none at the end of input"},
    {"progress", "(done: int, total: int, label: str = \"\", width: int = 30)", t_progress,
     "draw a progress bar on standard error, ending the line when done reaches total"},
    {"spinner", "(step: int, label: str = \"\")", t_spinner,
     "draw frame `step` of a spinner on standard error"},
    {"clear_line", "()", t_clear_line, "clear the spinner's or bar's line on standard error"},
};

const PlumNativeModule plum_module_terminal = {
    "terminal", "colours, styles, size, prompts, a progress bar and a spinner",
    functions,  sizeof functions / sizeof functions[0],
    NULL,       0,
};
