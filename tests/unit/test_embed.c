/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* The embedding API (include/plum/embed.h): runs, calls, values, host functions, errors. */
#include "check.h"
#include "plum/embed.h"
#include "stdlib/platform.h"
#include "suites.h"
#include "util/alloc.h"

#include <stdio.h>
#include <string.h>

static PlumStatus run(PlumState *S, const char *src) {
    return plum_run_string(S, "test.plum", src, strlen(src));
}

/* Call `name` with one int argument; the result's int in *out. */
static PlumStatus call_int(PlumState *S, const char *name, int64_t arg, int64_t *out) {
    PlumRef *a = plum_ref_int(S, arg);
    PlumRef *r = NULL;
    PlumStatus status = plum_call(S, name, &a, 1, &r);
    if (status == PLUM_OK && out != NULL && !plum_ref_as_int(r, out)) {
        status = PLUM_ERR_TYPE;
    }
    plum_ref_free(r);
    plum_ref_free(a);
    return status;
}

static void test_run_and_call(void) {
    CHECK(plum_api_version() == PLUM_API_VERSION);
    CHECK(strlen(plum_version_text()) >= 5);
    PlumState *S = plum_state_new();
    REQUIRE(S != NULL);
    CHECK(run(S, "branch twice(n: int) -> int {\n    return n * 2\n}\n"
                 "plant base = 10\n") == PLUM_OK);
    CHECK_STR(plum_error_code(S), "");
    int64_t n = 0;
    CHECK(call_int(S, "twice", 21, &n) == PLUM_OK);
    CHECK(n == 42);
    /* A later run sees what an earlier one declared. */
    CHECK(run(S, "branch plus_base(n: int) -> int => n + base + twice(1)\n") == PLUM_OK);
    CHECK(call_int(S, "plus_base", 1, &n) == PLUM_OK);
    CHECK(n == 13);
    /* A function held in a variable can be called too. */
    CHECK(run(S, "plant triple = (n: int) => n * 3\n") == PLUM_OK);
    CHECK(call_int(S, "triple", 5, &n) == PLUM_OK);
    CHECK(n == 15);
    /* A call with no result gives none. */
    CHECK(run(S, "branch nothing() {}\n") == PLUM_OK);
    PlumRef *r = NULL;
    CHECK(plum_call(S, "nothing", NULL, 0, &r) == PLUM_OK);
    CHECK(plum_ref_kind(r) == PLUM_KIND_NONE);
    plum_ref_free(r);
    CHECK(plum_call(S, "nothing", NULL, 0, NULL) == PLUM_OK);
    plum_state_free(S);
}

static void test_call_errors(void) {
    PlumState *S = plum_state_new();
    CHECK(run(S, "branch twice(n: int) -> int => n * 2\nplant x = 1\n") == PLUM_OK);
    PlumRef *r = plum_ref_int(S, 7); /* not consumed by a failing call */
    CHECK(call_int(S, "missing", 1, NULL) == PLUM_ERR_NOT_FOUND);
    CHECK(strstr(plum_error_message(S), "no function 'missing'") != NULL);
    CHECK(call_int(S, "x", 1, NULL) == PLUM_ERR_NOT_FOUND); /* a variable, not a function */
    CHECK(plum_call(S, "twice", NULL, 0, NULL) == PLUM_ERR_TYPE);
    CHECK(strstr(plum_error_message(S), "takes 1 argument, not 0") != NULL);
    PlumRef *s = plum_ref_str(S, "7", 1);
    PlumRef *out = plum_ref_int(S, 0);
    PlumRef *keep = out;
    CHECK(plum_call(S, "twice", &s, 1, &out) == PLUM_ERR_TYPE);
    CHECK(out == NULL); /* set to NULL on failure; the caller still owns `keep` */
    CHECK(strstr(plum_error_message(S), "expected int, got a str") != NULL);
    PlumRef *none_arg = NULL;
    CHECK(plum_call(S, "twice", &none_arg, 1, NULL) == PLUM_ERR_TYPE);
    CHECK(plum_call(S, NULL, NULL, 0, NULL) == PLUM_ERR_USAGE);
    int64_t n = 0;
    CHECK(plum_ref_as_int(r, &n) && n == 7);
    plum_ref_free(keep);
    plum_ref_free(s);
    plum_ref_free(r);
    /* A run that fails leaves nothing declared. */
    CHECK(run(S, "branch later() -> int => 1\nplant xs = [1]\ndrop(xs[3])\n") == PLUM_ERR_RUNTIME);
    CHECK(plum_call(S, "later", NULL, 0, NULL) == PLUM_ERR_NOT_FOUND);
    /* Parameters C can't pass. */
    CHECK(run(S, "tree P {\n    x: int\n}\nbranch px(p: P) -> int => p.x\n") == PLUM_OK);
    PlumRef *i = plum_ref_int(S, 1);
    CHECK(plum_call(S, "px", &i, 1, NULL) == PLUM_ERR_TYPE);
    CHECK(strstr(plum_error_message(S), "C can't pass") != NULL);
    plum_ref_free(i);
    plum_state_free(S);
}

/* A file of its own, for output and errors: nothing may be printed. */
static FILE *temp_file(const char *name, char *path, size_t size) {
    char dir[512];
    plum_os_temp_dir(dir, sizeof dir);
    snprintf(path, size, "%s/%s", dir, name);
    return fopen(path, "w+b");
}

static size_t file_text(FILE *f, char *buf, size_t size) {
    fflush(f);
    rewind(f);
    size_t n = fread(buf, 1, size - 1, f);
    buf[n] = '\0';
    return n;
}

static void test_errors(void) {
    PlumState *S = plum_state_new();
    char out_path[600], err_path[600], buf[2048];
    FILE *out = temp_file("plum-embed-test.out", out_path, sizeof out_path);
    FILE *err = temp_file("plum-embed-test.err", err_path, sizeof err_path);
    REQUIRE(out != NULL && err != NULL);
    CHECK(plum_set_output(S, out, err) == PLUM_OK);

    /* A compile error: code, place, message; nothing printed. */
    CHECK(run(S, "drop(1)\nplant n: int = \"three\"\n") == PLUM_ERR_COMPILE);
    CHECK(plum_error_code(S)[0] == 'E');
    CHECK_STR(plum_error_file(S), "test.plum");
    CHECK(plum_error_line(S) == 2);
    CHECK(plum_error_column(S) == 16);
    CHECK(strstr(plum_error_text(S), "test.plum:2:16: error[") != NULL);
    CHECK(plum_error_message(S)[0] != '\0');
    /* A syntax error. */
    CHECK(run(S, "plant = \n") == PLUM_ERR_COMPILE);
    CHECK(plum_error_line(S) == 1);

    /* A runtime error: its type, message, line and trace. */
    CHECK(run(S, "branch f(xs: list[int]) -> int {\n    return xs[9]\n}\ndrop(f([1]))\n") ==
          PLUM_ERR_RUNTIME);
    CHECK_STR(plum_error_code(S), "IndexError");
    CHECK(plum_error_line(S) == 2);
    CHECK(plum_error_column(S) == 0);
    CHECK_STR(plum_error_file(S), "test.plum");
    CHECK(strstr(plum_error_text(S), "in f, line 2") != NULL);
    /* An error the program throws and doesn't catch. */
    CHECK(run(S, "throw ValueError(\"bad value\")\n") == PLUM_ERR_RUNTIME);
    CHECK_STR(plum_error_code(S), "ValueError");
    CHECK_STR(plum_error_message(S), "bad value");
    /* A caught one is no error. */
    CHECK(run(S, "try {\n    throw ValueError(\"x\")\n} catch e {\n    drop(\"caught\")\n}\n") ==
          PLUM_OK);
    CHECK_STR(plum_error_code(S), "");
    /* An unreadable file. */
    CHECK(plum_run_file(S, "/no/such/dir/x.plum") == PLUM_ERR_IO);
    CHECK_STR(plum_error_file(S), "/no/such/dir/x.plum");
    /* Names that mean modules built into plum are refused. */
    CHECK(plum_run_string(S, "<stdlib x>", "drop(1)", 7) == PLUM_ERR_USAGE);
    CHECK(plum_run_string(S, NULL, "drop(2)\n", 8) == PLUM_OK);

    CHECK(file_text(err, buf, sizeof buf) == 0); /* not one error printed */
    file_text(out, buf, sizeof buf);
    CHECK_STR(buf, "caught\n2\n"); /* the compile error's drop(1) never ran */
    plum_state_free(S);
    fclose(out);
    fclose(err);
    remove(out_path);
    remove(err_path);
}

static void test_run_file(void) {
    char dir[512], path[600];
    plum_os_temp_dir(dir, sizeof dir);
    snprintf(path, sizeof path, "%s/plum-embed-test.plum", dir);
    FILE *f = fopen(path, "wb");
    REQUIRE(f != NULL);
    fputs("branch seven() -> int => 7\n", f);
    fclose(f);
    PlumState *S = plum_state_new();
    CHECK(plum_run_file(S, path) == PLUM_OK);
    PlumRef *r = NULL;
    int64_t n = 0;
    CHECK(plum_call(S, "seven", NULL, 0, &r) == PLUM_OK);
    CHECK(plum_ref_as_int(r, &n) && n == 7);
    plum_ref_free(r);
    plum_state_free(S);
    remove(path);
}

static PlumRef *int_list(PlumState *S, const int64_t *items, size_t n) {
    PlumRef *list = plum_ref_list(S);
    for (size_t i = 0; i < n; i++) {
        PlumRef *item = plum_ref_int(S, items[i]);
        plum_ref_list_push(list, item);
        plum_ref_free(item);
    }
    return list;
}

static void test_conversions(void) {
    PlumState *S = plum_state_new();
    CHECK(run(S, "branch mean(xs: list[float]) -> float {\n"
                 "    plant sum = 0.0\n"
                 "    for x in xs {\n"
                 "        sum += x\n"
                 "    }\n"
                 "    return sum / len(xs)\n"
                 "}\n"
                 "branch half(x: float) -> float => x / 2\n"
                 "branch total(m: map[str, int]) -> int {\n"
                 "    plant t = 0\n"
                 "    for k, v in m {\n"
                 "        t += v\n"
                 "    }\n"
                 "    return t\n"
                 "}\n"
                 "branch maybe(x: int?) -> str {\n"
                 "    if x == none {\n"
                 "        return \"none\"\n"
                 "    }\n"
                 "    return \"some\"\n"
                 "}\n"
                 "branch kind_of(j: Json) -> str => j.type_name()\n"
                 "branch first_null(j: Json) -> bool => j.at(0).is_null()\n"
                 "branch flag(b: bool) -> bool => not b\n"
                 "branch shout(s: str) -> str => s.upper()\n"
                 "branch grow(xs: list[int]) -> list[int] {\n"
                 "    xs.push(99)\n"
                 "    return xs\n"
                 "}\n"
                 "branch doc() -> Json => {\"a\": [1, 2.5, \"s\", good, none], \"n\": none}\n") ==
          PLUM_OK);
    if (plum_error_text(S)[0] != '\0') {
        fprintf(stderr, "%s", plum_error_text(S));
    }
    PlumRef *r = NULL;
    double f = 0;
    /* ints where floats are expected, also inside a list */
    int64_t items[] = {1, 2, 4};
    PlumRef *xs = int_list(S, items, 3);
    CHECK(plum_call(S, "mean", &xs, 1, &r) == PLUM_OK);
    CHECK(plum_ref_as_float(r, &f) && f > 2.33 && f < 2.34);
    plum_ref_free(r);
    PlumRef *seven = plum_ref_int(S, 7);
    CHECK(plum_call(S, "half", &seven, 1, &r) == PLUM_OK);
    CHECK(plum_ref_as_float(r, &f) && f == 3.5);
    CHECK(plum_ref_kind(r) == PLUM_KIND_FLOAT);
    plum_ref_free(r);

    /* maps */
    PlumRef *m = plum_ref_map(S);
    PlumRef *k = plum_ref_str(S, "a", 1);
    CHECK(plum_ref_map_set(m, k, seven));
    plum_ref_free(k);
    k = plum_ref_str(S, "b", 1);
    CHECK(plum_ref_map_set(m, k, seven));
    int64_t n = 0;
    CHECK(plum_call(S, "total", &m, 1, &r) == PLUM_OK);
    CHECK(plum_ref_as_int(r, &n) && n == 14);
    plum_ref_free(r);
    PlumRef *bad = plum_ref_map(S); /* a map[str, str] isn't a map[str, int] */
    CHECK(plum_ref_map_set(bad, k, k));
    CHECK(plum_call(S, "total", &bad, 1, &r) == PLUM_ERR_TYPE);
    CHECK(strstr(plum_error_message(S), "expected int, got a str") != NULL);
    plum_ref_free(bad);
    plum_ref_free(k);
    CHECK(plum_call(S, "total", &xs, 1, &r) == PLUM_ERR_TYPE);

    /* optionals, bools, strs */
    PlumRef *none = plum_ref_none(S);
    CHECK(plum_call(S, "maybe", &none, 1, &r) == PLUM_OK);
    CHECK_STR(plum_ref_as_str(r, NULL), "none");
    plum_ref_free(r);
    CHECK(plum_call(S, "maybe", &seven, 1, &r) == PLUM_OK);
    CHECK_STR(plum_ref_as_str(r, NULL), "some");
    plum_ref_free(r);
    PlumRef *t = plum_ref_bool(S, true);
    bool b = true;
    CHECK(plum_call(S, "flag", &t, 1, &r) == PLUM_OK);
    CHECK(plum_ref_as_bool(r, &b) && !b);
    plum_ref_free(r);
    CHECK(plum_call(S, "flag", &seven, 1, &r) == PLUM_ERR_TYPE); /* an int is no bool */
    CHECK(plum_call(S, "maybe", &t, 1, &r) == PLUM_ERR_TYPE);
    plum_ref_free(t);
    PlumRef *s = plum_ref_str(S, "h\xc3\xa9", 3);
    size_t len = 0;
    CHECK(plum_call(S, "shout", &s, 1, &r) == PLUM_OK);
    CHECK_STR(plum_ref_as_str(r, &len), "H\xc3\xa9"); /* upper() changes ASCII only */
    CHECK(len == 3);
    plum_ref_free(r);
    plum_ref_free(s);

    /* Json: none inside becomes a JSON null; maps and lists of JSON values */
    PlumRef *j = plum_ref_list(S);
    plum_ref_list_push(j, none);
    plum_ref_list_push(j, seven);
    CHECK(plum_call(S, "first_null", &j, 1, &r) == PLUM_OK);
    CHECK(plum_ref_as_bool(r, &b) && b);
    plum_ref_free(r);
    CHECK(plum_call(S, "kind_of", &m, 1, &r) == PLUM_OK);
    CHECK_STR(plum_ref_as_str(r, NULL), "object");
    plum_ref_free(r);
    PlumRef *null = plum_ref_null(S);
    CHECK(plum_ref_kind(null) == PLUM_KIND_NULL);
    CHECK(plum_call(S, "kind_of", &null, 1, &r) == PLUM_OK);
    CHECK_STR(plum_ref_as_str(r, NULL), "null");
    plum_ref_free(r);
    plum_ref_free(null);
    PlumRef *nested = plum_ref_list(S); /* a Json map's keys are str */
    PlumRef *im = plum_ref_map(S);
    CHECK(plum_ref_map_set(im, seven, seven));
    plum_ref_list_push(nested, im);
    CHECK(plum_call(S, "kind_of", &nested, 1, &r) == PLUM_ERR_TYPE);
    plum_ref_free(im);
    plum_ref_free(nested);
    plum_ref_free(j);

    /* Json results: lists, maps, JSON nulls */
    CHECK(plum_call(S, "doc", NULL, 0, &r) == PLUM_OK);
    CHECK(plum_ref_kind(r) == PLUM_KIND_MAP);
    CHECK(plum_ref_len(r) == 2);
    PlumRef *key = plum_ref_str(S, "a", 1);
    PlumRef *a = plum_ref_map_get(r, key);
    CHECK(plum_ref_kind(a) == PLUM_KIND_LIST && plum_ref_len(a) == 5);
    PlumRef *last = plum_ref_list_get(a, 4);
    CHECK(plum_ref_kind(last) == PLUM_KIND_NULL);
    CHECK(plum_ref_list_get(a, 5) == NULL);
    PlumRef *second = plum_ref_list_get(a, 1);
    CHECK(plum_ref_as_float(second, &f) && f == 2.5);
    CHECK(!plum_ref_as_int(second, &n));
    plum_ref_free(second);
    plum_ref_free(last);
    plum_ref_free(a);
    plum_ref_free(key);
    plum_ref_free(r);

    /* A list passed in is a value: the function's change doesn't reach it. */
    CHECK(plum_call(S, "grow", &xs, 1, &r) == PLUM_OK);
    CHECK(plum_ref_len(r) == 4);
    CHECK(plum_ref_len(xs) == 3);
    plum_ref_free(r);

    plum_ref_free(none);
    plum_ref_free(m);
    plum_ref_free(seven);
    plum_ref_free(xs);
    plum_state_free(S);
}

static void test_values(void) {
    PlumState *S = plum_state_new();
    CHECK(plum_ref_int(NULL, 1) == NULL);
    CHECK(plum_ref_str(S, "\xff", 1) == NULL); /* not UTF-8 */
    PlumRef *empty = plum_ref_str(S, NULL, 0);
    size_t len = 9;
    CHECK(empty != NULL && strcmp(plum_ref_as_str(empty, &len), "") == 0 && len == 0);
    plum_ref_free(empty);
    plum_ref_free(NULL);
    CHECK(plum_ref_copy(NULL) == NULL);
    CHECK(plum_ref_kind(NULL) == PLUM_KIND_OTHER);

    /* Safe accessors: the wrong kind is false, *out untouched. */
    PlumRef *i = plum_ref_int(S, -5);
    PlumRef *fl = plum_ref_float(S, 1.5);
    bool b = true;
    int64_t n = 99;
    double f = 0;
    CHECK(!plum_ref_as_bool(i, &b) && b);
    CHECK(!plum_ref_as_int(fl, &n) && n == 99);
    CHECK(plum_ref_as_float(i, &f) && f == -5.0);
    CHECK(plum_ref_as_str(i, NULL) == NULL);
    CHECK(plum_ref_len(i) == 0);
    CHECK(plum_ref_list_get(i, 0) == NULL);
    CHECK(!plum_ref_list_push(i, fl));
    CHECK(!plum_ref_map_set(i, i, fl));
    CHECK(plum_ref_map_keys(S, i) == NULL);
    /* Large ints round-trip (they are boxed in the NaN-boxed layout). */
    PlumRef *big = plum_ref_int(S, INT64_MIN);
    CHECK(plum_ref_as_int(big, &n) && n == INT64_MIN);
    plum_ref_free(big);

    /* Lists are values: a copy shares until one changes (copy-on-write). */
    PlumRef *list = plum_ref_list(S);
    CHECK(plum_ref_list_push(list, i));
    PlumRef *copy = plum_ref_copy(list);
    CHECK(plum_ref_list_push(copy, fl));
    CHECK(plum_ref_len(list) == 1 && plum_ref_len(copy) == 2);
    /* Pushing a list into itself copies it: no list holds itself. */
    CHECK(plum_ref_list_push(list, list));
    CHECK(plum_ref_len(list) == 2);
    PlumRef *inner = plum_ref_list_get(list, 1);
    CHECK(plum_ref_kind(inner) == PLUM_KIND_LIST && plum_ref_len(inner) == 1);
    plum_ref_free(inner);

    /* Maps: keys int, str or bool; set replaces; keys in order. */
    PlumRef *map = plum_ref_map(S);
    PlumRef *k1 = plum_ref_str(S, "one", 3);
    PlumRef *k2 = plum_ref_bool(S, false);
    CHECK(plum_ref_map_set(map, k1, i));
    CHECK(plum_ref_map_set(map, k2, fl));
    CHECK(plum_ref_map_set(map, k1, fl));
    CHECK(!plum_ref_map_set(map, fl, i)); /* a float is no key */
    CHECK(plum_ref_len(map) == 2);
    PlumRef *got = plum_ref_map_get(map, k1);
    CHECK(plum_ref_as_float(got, &f) && f == 1.5);
    plum_ref_free(got);
    CHECK(plum_ref_map_get(map, i) == NULL);
    PlumRef *mcopy = plum_ref_copy(map);
    CHECK(plum_ref_map_set(mcopy, i, i));
    CHECK(plum_ref_len(map) == 2 && plum_ref_len(mcopy) == 3);
    PlumRef *keys = plum_ref_map_keys(S, mcopy);
    CHECK(plum_ref_len(keys) == 3);
    PlumRef *k = plum_ref_list_get(keys, 0);
    CHECK_STR(plum_ref_as_str(k, NULL), "one");
    plum_ref_free(k);
    k = plum_ref_list_get(keys, 2);
    CHECK(plum_ref_as_int(k, &n) && n == -5);
    plum_ref_free(k);
    plum_ref_free(keys);
    CHECK(plum_ref_map_set(map, k1, map)); /* itself, as a value: copied */
    plum_ref_free(mcopy);
    plum_ref_free(map);
    plum_ref_free(k1);
    plum_ref_free(k2);
    plum_ref_free(copy);
    plum_ref_free(list);
    plum_ref_free(fl);
    plum_ref_free(i);
    plum_state_free(S);
}

/* ---- Host functions ------------------------------------------------- */

static PlumStatus h_add(PlumState *S, const PlumRef *const *args, size_t argc, PlumRef **result,
                        void *userdata) {
    int64_t a = 0, b = 0;
    int *calls = userdata;
    (*calls)++;
    if (argc != 2 || !plum_ref_as_int(args[0], &a) || !plum_ref_as_int(args[1], &b)) {
        return plum_throw(S, "add: bad arguments");
    }
    *result = plum_ref_int(S, a + b);
    return PLUM_OK;
}

static PlumStatus h_fail(PlumState *S, const PlumRef *const *args, size_t argc, PlumRef **result,
                         void *userdata) {
    (void)args;
    (void)argc;
    (void)result;
    (void)userdata;
    return plum_throw(S, "it failed in C");
}

/* Says it gives an int, gives a str. */
static PlumStatus h_liar(PlumState *S, const PlumRef *const *args, size_t argc, PlumRef **result,
                         void *userdata) {
    (void)args;
    (void)argc;
    (void)userdata;
    *result = plum_ref_str(S, "no", 2);
    return PLUM_OK;
}

/* Tries to start a run from inside one. */
static PlumStatus h_reenter(PlumState *S, const PlumRef *const *args, size_t argc, PlumRef **result,
                            void *userdata) {
    (void)args;
    (void)argc;
    (void)userdata;
    PlumStatus a = plum_run_string(S, NULL, "drop(1)\n", 8);
    PlumStatus b = plum_call(S, "use_add", NULL, 0, NULL);
    PlumStatus c = plum_register(S, "late", "() -> int", h_fail, NULL);
    *result = plum_ref_bool(S, a == PLUM_ERR_USAGE && b == PLUM_ERR_USAGE && c == PLUM_ERR_USAGE);
    return PLUM_OK;
}

/* list[str] -> map[str, int]: each word's length; and a float made from ints. */
static PlumStatus h_lengths(PlumState *S, const PlumRef *const *args, size_t argc, PlumRef **result,
                            void *userdata) {
    (void)argc;
    (void)userdata;
    PlumRef *map = plum_ref_map(S);
    for (size_t i = 0; i < plum_ref_len(args[0]); i++) {
        PlumRef *w = plum_ref_list_get(args[0], i);
        size_t len = 0;
        plum_ref_as_str(w, &len);
        PlumRef *n = plum_ref_int(S, (int64_t)len);
        plum_ref_map_set(map, w, n);
        plum_ref_free(n);
        plum_ref_free(w);
    }
    *result = map;
    return PLUM_OK;
}

static PlumStatus h_nothing(PlumState *S, const PlumRef *const *args, size_t argc, PlumRef **result,
                            void *userdata) {
    (void)S;
    (void)args;
    (void)argc;
    (void)result;
    (void)userdata;
    return PLUM_OK; /* NULL result: none */
}

static void test_host(void) {
    PlumState *S = plum_state_new();
    int calls = 0;
    CHECK(plum_register(S, "add", "(a: int, b: int) -> int", h_add, &calls) == PLUM_OK);
    CHECK(plum_register(S, "fail", "()", h_fail, NULL) == PLUM_OK);
    CHECK(plum_register(S, "liar", "() -> int", h_liar, NULL) == PLUM_OK);
    CHECK(plum_register(S, "reenter", "() -> bool", h_reenter, NULL) == PLUM_OK);
    CHECK(plum_register(S, "lengths", " ( words : list[ str ] ) -> map[str,int] ", h_lengths,
                        NULL) == PLUM_OK);
    CHECK(plum_register(S, "nothing", "(x: Json?) -> none", h_nothing, NULL) == PLUM_OK);
    CHECK(plum_register(S, "maybe", "() -> int?", h_nothing, NULL) == PLUM_OK);

    /* Signatures and names that are refused. */
    CHECK(plum_register(S, "add", "() -> int", h_add, NULL) == PLUM_ERR_USAGE);
    CHECK(strstr(plum_error_message(S), "already registered") != NULL);
    const char *bad[] = {"",
                         "(a: int",
                         "(a int) -> int",
                         "(a: integer) -> int",
                         "(a: int, a: int) -> int",
                         "(self: int) -> int",
                         "(a: map[float, int]) -> int",
                         "(a: none?) -> int",
                         "(a: int?\?) -> int",
                         "(a: int) -> int extra",
                         "(a: num) -> int",
                         "(a: int = 1) -> int",
                         "(a: list[int) -> int"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(plum_register(S, "bad", bad[i], h_add, NULL) == PLUM_ERR_USAGE);
    }
    CHECK(plum_register(S, "9lives", "()", h_add, NULL) == PLUM_ERR_USAGE);
    CHECK(plum_register(S, "a.b", "()", h_add, NULL) == PLUM_ERR_USAGE);
    CHECK(plum_register(S, "ok", "()", NULL, NULL) == PLUM_ERR_USAGE);

    CHECK(run(S, "seed host\n"
                 "seed host { add }\n"
                 "branch use_add() -> int => host.add(2, 3) + add(10, 20)\n"
                 "branch try_fail() -> str {\n"
                 "    try {\n"
                 "        host.fail()\n"
                 "    } catch e {\n"
                 "        return e.message\n"
                 "    }\n"
                 "    return \"no error\"\n"
                 "}\n"
                 "branch use_fail() => host.fail()\n"
                 "branch use_liar() -> int => host.liar()\n"
                 "branch use_reenter() -> bool => host.reenter()\n"
                 "branch use_lengths() -> int {\n"
                 "    plant m = host.lengths([\"ab\", \"cde\"])\n"
                 "    return m[\"ab\"] * 10 + m[\"cde\"]\n"
                 "}\n"
                 "branch use_nothing() -> bool {\n"
                 "    host.nothing(none)\n"
                 "    return host.maybe() == none\n"
                 "}\n") == PLUM_OK);
    if (plum_error_text(S)[0] != '\0') {
        fprintf(stderr, "%s", plum_error_text(S));
    }
    PlumRef *r = NULL;
    int64_t n = 0;
    bool b = false;
    CHECK(plum_call(S, "use_add", NULL, 0, &r) == PLUM_OK);
    CHECK(plum_ref_as_int(r, &n) && n == 35);
    CHECK(calls == 2);
    plum_ref_free(r);
    CHECK(plum_call(S, "try_fail", NULL, 0, &r) == PLUM_OK);
    CHECK_STR(plum_ref_as_str(r, NULL), "it failed in C");
    plum_ref_free(r);
    CHECK(plum_call(S, "use_fail", NULL, 0, &r) == PLUM_ERR_RUNTIME);
    CHECK_STR(plum_error_code(S), "Error");
    CHECK_STR(plum_error_message(S), "it failed in C");
    CHECK(plum_error_line(S) == 12);
    CHECK(plum_call(S, "use_liar", NULL, 0, &r) == PLUM_ERR_RUNTIME);
    CHECK(strstr(plum_error_message(S), "host.liar returned a value that doesn't fit: expected "
                                        "int, got a str") != NULL);
    CHECK(plum_call(S, "use_reenter", NULL, 0, &r) == PLUM_OK);
    CHECK(plum_ref_as_bool(r, &b) && b);
    plum_ref_free(r);
    CHECK(plum_call(S, "use_lengths", NULL, 0, &r) == PLUM_OK);
    CHECK(plum_ref_as_int(r, &n) && n == 23);
    plum_ref_free(r);
    CHECK(plum_call(S, "use_nothing", NULL, 0, &r) == PLUM_OK);
    CHECK(plum_ref_as_bool(r, &b) && b);
    plum_ref_free(r);

    /* A host function registered after a run is there for the next one. */
    CHECK(plum_register(S, "later", "(x: float) -> float", h_nothing, NULL) == PLUM_OK);
    CHECK(run(S, "seed host\nbranch use_later() -> float => host.later(1)\n") == PLUM_OK);
    CHECK(plum_call(S, "use_later", NULL, 0, &r) == PLUM_ERR_RUNTIME); /* none isn't a float */
    CHECK(run(S, "seed host { missing }\n") == PLUM_ERR_COMPILE);
    CHECK(run(S, "seed host\nhost.add(\"a\", 1)\n") == PLUM_ERR_COMPILE); /* checked types */
    plum_state_free(S);

    /* Without registering anything, host is an empty module. */
    S = plum_state_new();
    CHECK(run(S, "seed host\n") == PLUM_OK);
    CHECK(run(S, "seed host { add }\n") == PLUM_ERR_COMPILE);
    plum_state_free(S);
}

static void test_limits_and_exit(void) {
    PlumState *S = plum_state_new();
    CHECK(plum_set_limits(S, 1000, 0) == PLUM_OK);
    CHECK(run(S, "branch spin() {\n    while good {}\n}\nbranch quick() -> int => 1\n") == PLUM_OK);
    CHECK(call_int(S, "quick", 0, NULL) == PLUM_ERR_TYPE); /* takes no argument */
    PlumRef *r = NULL;
    for (int i = 0; i < 3; i++) { /* each call has the whole budget */
        CHECK(plum_call(S, "quick", NULL, 0, &r) == PLUM_OK);
        plum_ref_free(r);
    }
    CHECK(!plum_finished(S));
    CHECK(plum_call(S, "spin", NULL, 0, NULL) == PLUM_ERR_LIMIT);
    CHECK(strstr(plum_error_message(S), "stopped after 1000 steps") != NULL);
    CHECK(plum_finished(S));
    CHECK(plum_call(S, "quick", NULL, 0, &r) == PLUM_ERR_USAGE);
    CHECK(run(S, "drop(1)\n") == PLUM_ERR_USAGE);
    plum_state_free(S);

    S = plum_state_new();
    CHECK(plum_set_limits(S, 0, -1) == PLUM_ERR_USAGE);
    CHECK(plum_set_limits(S, 0, 1 << 20) == PLUM_OK);
    CHECK(run(S, "plant xs: list[str] = []\nwhile good {\n    xs.push(\"some text "
                 "\".repeat(100))\n}\n") == PLUM_ERR_LIMIT);
    CHECK(strstr(plum_error_message(S), "bytes, the limit of this run") != NULL);
    plum_state_free(S);

    S = plum_state_new();
    CHECK(run(S, "exit(3)\n") == PLUM_EXITED);
    CHECK(plum_exit_code(S) == 3);
    CHECK(plum_finished(S));
    CHECK(run(S, "drop(1)\n") == PLUM_ERR_USAGE);
    plum_state_free(S);

    /* The sandbox refuses files. */
    S = plum_state_new();
    CHECK(plum_set_sandbox(S, true) == PLUM_OK);
    CHECK(run(S, "seed fs\nfs.read(\"/etc/hostname\")\n") == PLUM_ERR_RUNTIME);
    CHECK_STR(plum_error_code(S), "IOError");
    plum_state_free(S);
}

/* ---- What reviews of the API found ---------------------------------- */

/* Changes the list it was lent anyway, casting away the const. */
static PlumStatus h_push(PlumState *S, const PlumRef *const *args, size_t argc, PlumRef **result,
                         void *userdata) {
    (void)argc;
    (void)result;
    (void)userdata;
    PlumRef *x = plum_ref_int(S, 99);
    plum_ref_list_push((PlumRef *)(uintptr_t)args[0], x);
    plum_ref_free(x);
    return PLUM_OK;
}

/* Gives back the argument it was lent, as it is. */
static PlumStatus h_same(PlumState *S, const PlumRef *const *args, size_t argc, PlumRef **result,
                         void *userdata) {
    (void)S;
    (void)argc;
    (void)userdata;
    *result = (PlumRef *)(uintptr_t)args[0];
    return PLUM_OK;
}

/* Gives back the argument lent to it, with one more item: the copy way. */
static PlumStatus h_more(PlumState *S, const PlumRef *const *args, size_t argc, PlumRef **result,
                         void *userdata) {
    (void)argc;
    (void)userdata;
    PlumRef *copy = plum_ref_copy(args[0]);
    PlumRef *x = plum_ref_int(S, 5);
    plum_ref_list_push(copy, x);
    plum_ref_free(x);
    *result = copy;
    return PLUM_OK;
}

/* A lent argument is the program's value: a host function that changes
 * it, or returns it, can't free it or change it under the program. */
static void test_lent_arguments(void) {
    PlumState *S = plum_state_new();
    CHECK(plum_register(S, "push", "(xs: list[int])", h_push, NULL) == PLUM_OK);
    CHECK(plum_register(S, "same", "(s: str) -> str", h_same, NULL) == PLUM_OK);
    CHECK(plum_register(S, "more", "(xs: list[int]) -> list[int]", h_more, NULL) == PLUM_OK);
    CHECK(run(S, "seed host\n"
                 "plant xs = [1, 2, 3]\n"
                 "host.push(xs)\n"
                 "plant ys = [\"a\" + \"b\"]\n"
                 "branch total() -> int {\n"
                 "    plant sum = 0\n"
                 "    for x in xs {\n"
                 "        sum += x\n"
                 "    }\n"
                 "    return sum * 100 + len(ys)\n"
                 "}\n"
                 "branch same(s: str) -> str => host.same(s + \"!\")\n"
                 "branch more() -> int {\n"
                 "    plant zs = [1]\n"
                 "    plant ws = host.more(zs)\n"
                 "    return len(zs) * 10 + len(ws)\n"
                 "}\n") == PLUM_OK);
    int64_t n = 0;
    PlumRef *r = NULL;
    CHECK(plum_call(S, "total", NULL, 0, &r) == PLUM_OK);
    CHECK(plum_ref_as_int(r, &n) && n == 601); /* xs is still [1, 2, 3] */
    plum_ref_free(r);
    PlumRef *s = plum_ref_str(S, "hi", 2);
    CHECK(plum_call(S, "same", &s, 1, &r) == PLUM_OK);
    CHECK_STR(plum_ref_as_str(r, NULL), "hi!");
    plum_ref_free(r);
    plum_ref_free(s);
    CHECK(plum_call(S, "more", NULL, 0, &r) == PLUM_OK);
    CHECK(plum_ref_as_int(r, &n) && n == 12);
    plum_ref_free(r);
    plum_state_free(S);
}

/* Each run and call is a whole run, as `plum run` is: the tasks it spawns
 * finish (or are stopped) before it returns, and their errors are its. */
static void test_tasks(void) {
    PlumState *S = plum_state_new();
    char out_path[600], err_path[600], buf[2048];
    FILE *out = temp_file("plum-embed-tasks.out", out_path, sizeof out_path);
    FILE *err = temp_file("plum-embed-tasks.err", err_path, sizeof err_path);
    REQUIRE(out != NULL && err != NULL);
    CHECK(plum_set_output(S, out, err) == PLUM_OK);
    /* A task that fails fails its run, with its own file and line. */
    const char *setup = "branch work() {\n    drop(\"work runs\")\n    plant xs = [1]\n"
                        "    drop(xs[3])\n}\nspawn work()\n";
    CHECK(plum_run_string(S, "setup.plum", setup, strlen(setup)) == PLUM_ERR_RUNTIME);
    CHECK_STR(plum_error_code(S), "IndexError");
    CHECK_STR(plum_error_file(S), "setup.plum");
    CHECK(plum_error_line(S) == 4);
    CHECK(strstr(plum_error_text(S), "nothing waited for") != NULL);
    /* The next run is its own, and declares what it declares. */
    const char *rules = "branch helper() -> int => 1\n";
    CHECK(plum_run_string(S, "rules.plum", rules, strlen(rules)) == PLUM_OK);
    CHECK(plum_call(S, "helper", NULL, 0, NULL) == PLUM_OK);
    /* A task runs before its run returns. */
    CHECK(run(S, "branch bg() {\n    drop(\"bg ran\")\n}\nspawn bg()\n") == PLUM_OK);
    CHECK(run(S, "branch spawner() -> int {\n    spawn bg()\n    return 1\n}\n") == PLUM_OK);
    CHECK(plum_call(S, "spawner", NULL, 0, NULL) == PLUM_OK);
    /* A task still waiting when its run ends is stopped: a later run that
     * sends to its channel doesn't wake it. */
    CHECK(run(S, "plant ch = Channel[int](capacity: 1)\n"
                 "branch waiter() {\n    drop(\"got\", ch.receive())\n}\n"
                 "spawn waiter()\n") == PLUM_OK);
    CHECK(run(S, "ch.send(7)\ndrop(\"sent\")\n") == PLUM_OK);
    CHECK(file_text(err, buf, sizeof buf) == 0);
    file_text(out, buf, sizeof buf);
    CHECK_STR(buf, "work runs\nbg ran\nbg ran\nsent\n");
    plum_state_free(S);
    fclose(out);
    fclose(err);
    remove(out_path);
    remove(err_path);
}

/* A function's runtime errors name the file that declared it, not the
 * last run's. */
static void test_error_file(void) {
    PlumState *S = plum_state_new();
    const char *first = "branch boom() -> int {\n    plant xs = [1]\n    return xs[5]\n}\n";
    CHECK(plum_run_string(S, "first.plum", first, strlen(first)) == PLUM_OK);
    CHECK(plum_run_string(S, "second.plum", "plant y = 1\n", 12) == PLUM_OK);
    CHECK(plum_call(S, "boom", NULL, 0, NULL) == PLUM_ERR_RUNTIME);
    CHECK_STR(plum_error_file(S), "first.plum");
    CHECK(plum_error_line(S) == 3);
    CHECK(strncmp(plum_error_text(S), "first.plum:3:", 13) == 0);
    plum_state_free(S);
}

static PlumStatus h_21(PlumState *S, const PlumRef *const *args, size_t argc, PlumRef **result,
                       void *userdata) {
    (void)args;
    (void)argc;
    (void)userdata;
    *result = plum_ref_int(S, 21);
    return PLUM_OK;
}

/* A module the program imports can seed host too. */
static void test_import_host(void) {
    char dir[512], lib[600], main_path[600];
    plum_os_temp_dir(dir, sizeof dir);
    snprintf(lib, sizeof lib, "%s/plumembedlib.plum", dir);
    snprintf(main_path, sizeof main_path, "%s/plum-embed-main.plum", dir);
    FILE *f = fopen(lib, "wb");
    REQUIRE(f != NULL);
    fputs("seed host\nbranch twice() -> int {\n    return host.g() * 2\n}\n", f);
    fclose(f);
    PlumState *S = plum_state_new();
    CHECK(plum_register(S, "g", "() -> int", h_21, NULL) == PLUM_OK);
    const char *src = "seed ./plumembedlib\nbranch go() -> int => plumembedlib.twice()\n";
    CHECK(plum_run_string(S, main_path, src, strlen(src)) == PLUM_OK);
    if (plum_error_text(S)[0] != '\0') {
        fprintf(stderr, "%s", plum_error_text(S));
    }
    PlumRef *r = NULL;
    int64_t n = 0;
    CHECK(plum_call(S, "go", NULL, 0, &r) == PLUM_OK);
    CHECK(plum_ref_as_int(r, &n) && n == 42);
    plum_ref_free(r);
    plum_state_free(S);
    remove(lib);
}

/* One allocation past the memory limit, with no step after it, still
 * fails the run. */
static void test_memory_limit_one_step(void) {
    PlumState *S = plum_state_new();
    CHECK(plum_set_limits(S, 0, 1 << 20) == PLUM_OK);
    CHECK(run(S, "branch big() -> int {\n    plant s = \"ab\".repeat(2000000)\n"
                 "    return len(s)\n}\n") == PLUM_OK);
    PlumRef *r = NULL;
    CHECK(plum_call(S, "big", NULL, 0, &r) == PLUM_ERR_LIMIT);
    CHECK(r == NULL);
    CHECK(strstr(plum_error_message(S), "bytes, the limit of this run") != NULL);
    CHECK(plum_finished(S));
    plum_state_free(S);
}

/* Every allocation a state and its values make is freed. */
static void test_no_leaks(void) {
    PlumAllocStats stats;
    plum_alloc_set_stats(&stats);
    PlumState *S = plum_state_new();
    int calls = 0;
    plum_register(S, "add", "(a: int, b: int) -> int", h_add, &calls);
    plum_register(S, "fail", "()", h_fail, NULL);
    run(S, "seed host\nbranch f(xs: list[float], m: map[str, Json]) -> list[float] {\n"
           "    xs.push(host.add(1, 2))\n    return xs\n}\n"
           "branch g() => host.fail()\nplant keep = [\"kept\"]\n");
    PlumRef *xs = plum_ref_list(S);
    PlumRef *one = plum_ref_int(S, 1);
    plum_ref_list_push(xs, one);
    PlumRef *m = plum_ref_map(S);
    PlumRef *k = plum_ref_str(S, "k", 1);
    PlumRef *none = plum_ref_none(S);
    plum_ref_map_set(m, k, none);
    PlumRef *args[2] = {xs, m};
    PlumRef *r = NULL;
    CHECK(plum_call(S, "f", args, 2, &r) == PLUM_OK);
    CHECK(plum_ref_len(r) == 2);
    CHECK(plum_call(S, "g", NULL, 0, NULL) == PLUM_ERR_RUNTIME);
    CHECK(plum_call(S, "f", args, 1, NULL) == PLUM_ERR_TYPE);
    run(S, "plant broken: int = \"x\"\n");
    run(S, "drop([1][4])\n");
    plum_ref_free(r);
    plum_ref_free(none);
    plum_ref_free(k);
    plum_ref_free(m);
    plum_ref_free(one);
    plum_ref_free(xs);
    plum_state_free(S);
    plum_alloc_set_stats(NULL);
    CHECK(stats.allocations == stats.frees);
    if (stats.bytes_known) {
        CHECK(stats.bytes_in_use == 0);
    }
}

void plum_test_embed(void) {
    test_run_and_call();
    test_call_errors();
    test_errors();
    test_run_file();
    test_conversions();
    test_values();
    test_host();
    test_limits_and_exit();
    test_lent_arguments();
    test_tasks();
    test_error_file();
    test_import_host();
    test_memory_limit_one_step();
    test_no_leaks();
}
