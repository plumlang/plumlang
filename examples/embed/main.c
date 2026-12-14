/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * Embedding Plumlang in a C program (docs/embedding.md): run a script,
 * call its functions with C values, give it a C function to call, and
 * read its errors. Built and run by `make embed-example`, and by CMake as
 * plum_embed_example; it exits 1 if anything is not as expected.
 */
#include <plum/embed.h>

#include <stdio.h>
#include <string.h>

/* The script: its functions are what the C program calls. */
static const char script[] = "seed host\n"
                             "\n"
                             "branch total(prices: list[float], tax: float) -> float {\n"
                             "    plant sum = 0.0\n"
                             "    for p in prices {\n"
                             "        sum += p\n"
                             "    }\n"
                             "    return sum * (1.0 + tax)\n"
                             "}\n"
                             "\n"
                             "branch counts(words: list[str]) -> map[str, int] {\n"
                             "    plant seen: map[str, int] = {:}\n"
                             "    for w in words {\n"
                             "        if w in seen {\n"
                             "            seen[w] += 1\n"
                             "        } else {\n"
                             "            seen[w] = 1\n"
                             "        }\n"
                             "    }\n"
                             "    return seen\n"
                             "}\n"
                             "\n"
                             "branch welcome(name: str) -> str {\n"
                             "    return host.greeting(name) + \"!\"\n"
                             "}\n"
                             "\n"
                             "drop(\"script loaded\")\n";

static int failures = 0;

static void expect(int ok, const char *what) {
    if (!ok) {
        fprintf(stderr, "embed example: unexpected: %s\n", what);
        failures++;
    }
}

/* host.greeting(name: str) -> str, written in C. */
static PlumStatus greeting(PlumState *S, const PlumRef *const *args, size_t argc, PlumRef **result,
                           void *userdata) {
    const char *salutation = userdata;
    size_t len = 0;
    const char *name = plum_ref_as_str(args[0], &len); /* checked: the signature says str */
    (void)argc;
    if (len == 0) {
        return plum_throw(S, "greeting: the name is empty");
    }
    char text[256];
    int n = snprintf(text, sizeof text, "%s, %.*s", salutation, (int)len, name);
    *result = plum_ref_str(S, text, n > 0 && (size_t)n < sizeof text ? (size_t)n : 0);
    return PLUM_OK;
}

int main(void) {
    if (plum_api_version() < PLUM_API_VERSION) {
        fprintf(stderr, "libplum is older than this program's header\n");
        return 1;
    }
    PlumState *S = plum_state_new();
    plum_set_limits(S, 10000000, 0); /* at most ten million steps per run or call */
    expect(plum_register(S, "greeting", "(name: str) -> str", greeting, "Hello") == PLUM_OK,
           "register");

    if (plum_run_string(S, "rules.plum", script, strlen(script)) != PLUM_OK) {
        fprintf(stderr, "%s", plum_error_text(S));
        plum_state_free(S);
        return 1;
    }
    fflush(stdout);

    /* total([9.5, 20, 0.5], 0.1): the int 20 is taken as a float. */
    PlumRef *prices = plum_ref_list(S);
    PlumRef *item = plum_ref_float(S, 9.5);
    plum_ref_list_push(prices, item);
    plum_ref_free(item);
    item = plum_ref_int(S, 20);
    plum_ref_list_push(prices, item);
    plum_ref_free(item);
    item = plum_ref_float(S, 0.5);
    plum_ref_list_push(prices, item);
    plum_ref_free(item);
    PlumRef *tax = plum_ref_float(S, 0.1);
    PlumRef *args[2] = {prices, tax};
    PlumRef *result = NULL;
    double sum = 0;
    expect(plum_call(S, "total", args, 2, &result) == PLUM_OK, "total");
    expect(plum_ref_as_float(result, &sum), "total's result is a float");
    printf("total: %.2f\n", sum);
    plum_ref_free(result);
    plum_ref_free(tax);

    /* The wrong type: a list is not a float. Nothing runs, nothing is printed. */
    PlumRef *wrong[2] = {prices, prices};
    expect(plum_call(S, "total", wrong, 2, &result) == PLUM_ERR_TYPE, "total with a list");
    printf("refused: %s\n", plum_error_message(S));
    plum_ref_free(prices);

    /* counts(["plum", "pear", "plum"]) gives a map[str, int]. */
    PlumRef *words = plum_ref_list(S);
    const char *list[] = {"plum", "pear", "plum"};
    for (size_t i = 0; i < 3; i++) {
        item = plum_ref_str(S, list[i], strlen(list[i]));
        plum_ref_list_push(words, item);
        plum_ref_free(item);
    }
    expect(plum_call(S, "counts", &words, 1, &result) == PLUM_OK, "counts");
    expect(plum_ref_kind(result) == PLUM_KIND_MAP, "counts gives a map");
    PlumRef *keys = plum_ref_map_keys(S, result);
    for (size_t i = 0; i < plum_ref_len(keys); i++) {
        PlumRef *key = plum_ref_list_get(keys, i);
        PlumRef *count = plum_ref_map_get(result, key);
        int64_t n = 0;
        expect(plum_ref_as_int(count, &n), "a count is an int");
        printf("count: %s = %lld\n", plum_ref_as_str(key, NULL), (long long)n);
        plum_ref_free(count);
        plum_ref_free(key);
    }
    plum_ref_free(keys);
    plum_ref_free(result);
    plum_ref_free(words);

    /* welcome("Ada") calls host.greeting, in C. */
    PlumRef *name = plum_ref_str(S, "Ada", 3);
    expect(plum_call(S, "welcome", &name, 1, &result) == PLUM_OK, "welcome");
    printf("welcome: %s\n", plum_ref_as_str(result, NULL));
    plum_ref_free(result);
    plum_ref_free(name);

    /* host.greeting throws for an empty name: an Error in the program. */
    name = plum_ref_str(S, "", 0);
    expect(plum_call(S, "welcome", &name, 1, &result) == PLUM_ERR_RUNTIME, "welcome('')");
    printf("error: %s: %s (%s, line %d)\n", plum_error_code(S), plum_error_message(S),
           plum_error_file(S), plum_error_line(S));
    plum_ref_free(name);

    /* A compile error: where it is, and its code in docs/errors.md. */
    const char *broken = "plant n: int = \"three\"\n";
    expect(plum_run_string(S, "broken.plum", broken, strlen(broken)) == PLUM_ERR_COMPILE,
           "a type error");
    printf("compile error: %s at %s:%d:%d\n", plum_error_code(S), plum_error_file(S),
           plum_error_line(S), plum_error_column(S));

    /* A runtime error, caught by nothing in the program. */
    const char *failing = "plant xs = [1, 2]\ndrop(xs[5])\n";
    expect(plum_run_string(S, "failing.plum", failing, strlen(failing)) == PLUM_ERR_RUNTIME,
           "an index error");
    printf("runtime error: %s at %s:%d\n", plum_error_code(S), plum_error_file(S),
           plum_error_line(S));

    plum_state_free(S);
    if (failures > 0) {
        return 1;
    }
    printf("ok\n");
    return 0;
}
