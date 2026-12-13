/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* The os module: the program's arguments, the environment, running
 * commands. */
#include "stdlib/native.h"

#include "stdlib/platform.h"
#include "vm/table.h"

#include <stdlib.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

static bool os_args(ARGS) {
    (void)args;
    (void)argc;
    int count = plum_native_argc(n);
    /* the first one is the program's file; its own arguments follow */
    PlumList *out = plum_list_new(count > 1 ? (size_t)count - 1 : 0);
    for (int i = 1; i < count; i++) {
        const char *a = plum_native_arg(n, i);
        plum_list_push(out, plum_str_value(a, strlen(a)));
    }
    *result = plum_obj(&out->obj);
    return true;
}

static bool os_env(ARGS) {
    (void)n;
    (void)argc;
    const char *v = getenv(plum_as_string(args[0])->chars);
    *result = v != NULL ? plum_str_value(v, strlen(v)) : plum_none();
    return true;
}

/* A variable's name: not empty, no '=' and no zero byte. */
static bool env_name_ok(PlumNative *n, const char *who, const PlumString *name) {
    if (name->len == 0 || memchr(name->chars, '=', name->len) != NULL ||
        memchr(name->chars, '\0', name->len) != NULL) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s(): '%s' isn't a variable's name; a name is not empty and has "
                                 "no '=' or zero byte",
                                 who, name->chars);
    }
    return true;
}

static bool os_set_env(ARGS) {
    (void)argc;
    const PlumString *name = plum_as_string(args[0]);
    const PlumString *value = plum_as_string(args[1]);
    if (!env_name_ok(n, "set_env", name)) {
        return false;
    }
    if (memchr(value->chars, '\0', value->len) != NULL) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "set_env(): the value of %s contains a zero byte", name->chars);
    }
    int err = plum_os_set_env(name->chars, value->chars);
    if (err != 0) {
        return plum_native_throw(n, PLUM_ERROR_IO, "set_env(): %s can't be set: %s", name->chars,
                                 strerror(err));
    }
    *result = plum_none();
    return true;
}

static bool os_unset_env(ARGS) {
    (void)argc;
    const PlumString *name = plum_as_string(args[0]);
    if (!env_name_ok(n, "unset_env", name)) {
        return false;
    }
    int err = plum_os_set_env(name->chars, NULL);
    if (err != 0) {
        return plum_native_throw(n, PLUM_ERROR_IO, "unset_env(): %s can't be removed: %s",
                                 name->chars, strerror(err));
    }
    *result = plum_none();
    return true;
}

static void add_env(void *ctx, const char *entry) {
    /* "NAME=value"; Windows also keeps "=C:=C:\\" entries, which aren't variables */
    const char *eq = strchr(entry, '=');
    if (eq == NULL || eq == entry) {
        return;
    }
    plum_table_put(ctx, plum_str_value(entry, (size_t)(eq - entry)),
                   plum_str_value(eq + 1, strlen(eq + 1)));
}

static bool os_environment(ARGS) {
    (void)args;
    (void)argc;
    PlumTable *map = plum_native_new_map(n);
    plum_os_each_env(add_env, map);
    *result = plum_obj(&map->obj);
    return true;
}

static bool os_platform(ARGS) {
    (void)n;
    (void)args;
    (void)argc;
    const char *name = plum_os_name();
    *result = plum_str_value(name, strlen(name));
    return true;
}

static bool os_cwd(ARGS) {
    (void)args;
    (void)argc;
    char buf[4096];
    if (!plum_os_cwd(buf, sizeof buf)) {
        return plum_native_throw(n, PLUM_ERROR_IO, "cwd(): the working directory can't be read");
    }
    *result = plum_str_value(buf, strlen(buf));
    return true;
}

/* run(command): through the system's shell; its exit code. */
static bool os_run(ARGS) {
    (void)argc;
    const PlumString *cmd = plum_as_string(args[0]);
    if (memchr(cmd->chars, '\0', cmd->len) != NULL) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "run(): the command contains a zero byte");
    }
    fflush(plum_native_out(n)); /* the command's output comes after ours */
    fflush(plum_native_err(n));
    int status = system(cmd->chars);
    if (status == -1) {
        return plum_native_throw(n, PLUM_ERROR_IO, "run(): the command couldn't be started");
    }
#if !defined(_WIN32)
    /* the shell's exit status, as the shell reports it */
    if ((status & 0x7F) == 0) {
        status = (status >> 8) & 0xFF;
    } else {
        status = 128 + (status & 0x7F); /* ended by a signal */
    }
#endif
    *result = plum_int(status);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"args", "() -> list[str]", os_args,
     "the arguments after the program's file: plum run app.plum a b gives [\"a\", \"b\"]"},
    {"env", "(name: str) -> str?", os_env, "an environment variable, or none if it isn't set"},
    {"platform", "() -> str", os_platform,
     "\"linux\", \"macos\", \"windows\", \"unix\", or \"wasm\" in the browser"},
    {"cwd", "() -> str", os_cwd, "the working directory"},
    {"run", "(command: str) -> int", os_run,
     "run a command through the system's shell and give its exit code"},
    {"set_env", "(name: str, value: str)", os_set_env,
     "set an environment variable, for this program and the programs it starts"},
    {"unset_env", "(name: str)", os_unset_env,
     "remove an environment variable (fine if it isn't set)"},
    {"environment", "() -> map[str, str]", os_environment, "every environment variable, by name"},
};

const PlumNativeModule plum_module_os = {
    "os",      "the program's arguments, the environment and running commands",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
