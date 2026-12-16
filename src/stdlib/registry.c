/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "stdlib/native.h"

#include <string.h>

static const PlumNativeModule *const modules[] = {
    &plum_module_math,         &plum_module_str,
    &plum_module_io,           &plum_module_os,
    &plum_module_time,         &plum_module_fs,
    &plum_module_json,         &plum_module_json_value,
    &plum_module_tasks,        &plum_module_net,
    &plum_module_listener,     &plum_module_connection,
    &plum_module_udp,          &plum_module_hash,
    &plum_module_pkg,          &plum_module_pathlib,
    &plum_module_base64,       &plum_module_hex,
    &plum_module_utf8,         &plum_module_csv,
    &plum_module_uuid,         &plum_module_semver,
    &plum_module_url,          &plum_module_toml,
    &plum_module_crypto,       &plum_module_diff,
    &plum_module_stats,        &plum_module_dotenv,
    &plum_module_ini,          &plum_module_compress,
    &plum_module_archive,      &plum_module_bigint_core,
    &plum_module_random,       &plum_module_regex,
    &plum_module_decimal_core, &plum_module_html,
    &plum_module_zone,         &plum_module_process,
    &plum_module_mime,         &plum_module_terminal,
    &plum_module_text,         &plum_module_yaml,
    &plum_module_xml,          &plum_module_markdown,
    &plum_module_template,     &plum_module_websocket_core,
    &plum_module_sqlite_core,  &plum_module_ffi_core,
    &plum_module_pointer,
};

#define MODULE_COUNT (sizeof modules / sizeof modules[0])

/* A function's number is its module's place times 256 plus its own, below
 * the host program's numbers. */
_Static_assert(MODULE_COUNT * 256 <= PLUM_NATIVE_HOST_ID,
               "too many modules for the native numbers below PLUM_NATIVE_HOST_ID");

const PlumNativeModule *plum_native_module(const char *name) {
    for (size_t i = 0; i < MODULE_COUNT; i++) {
        if (strcmp(modules[i]->name, name) == 0) {
            return modules[i];
        }
    }
    return NULL;
}

bool plum_native_is_methods(const PlumNativeModule *m) {
    return m == &plum_module_str || m == &plum_module_json_value || m == &plum_module_tasks ||
           m == &plum_module_listener || m == &plum_module_connection || m == &plum_module_udp ||
           m == &plum_module_pointer;
}

const PlumNativeModule *plum_native_handle_methods(const char *name) {
    return strcmp(name, "Listener") == 0     ? &plum_module_listener
           : strcmp(name, "Connection") == 0 ? &plum_module_connection
           : strcmp(name, "UdpSocket") == 0  ? &plum_module_udp
           : strcmp(name, "Pointer") == 0    ? &plum_module_pointer
                                             : NULL;
}

bool plum_native_is_internal(const PlumNativeModule *m) {
    return m == &plum_module_pkg || m == &plum_module_bigint_core ||
           m == &plum_module_decimal_core || m == &plum_module_zone || m == &plum_module_process ||
           m == &plum_module_websocket_core || m == &plum_module_sqlite_core ||
           m == &plum_module_ffi_core;
}

const PlumNativeModule *plum_native_module_at(size_t i) {
    for (size_t k = 0; k < MODULE_COUNT; k++) {
        if (plum_native_is_internal(modules[k])) {
            continue;
        }
        if (i-- == 0) {
            return modules[k];
        }
    }
    return NULL;
}

const PlumNativeFunction *plum_native_function(const PlumNativeModule *m, const char *name) {
    for (size_t i = 0; i < m->function_count; i++) {
        if (strcmp(m->functions[i].name, name) == 0) {
            return &m->functions[i];
        }
    }
    return NULL;
}

const PlumNativeConstant *plum_native_constant(const PlumNativeModule *m, const char *name) {
    for (size_t i = 0; i < m->constant_count; i++) {
        if (strcmp(m->constants[i].name, name) == 0) {
            return &m->constants[i];
        }
    }
    return NULL;
}

const char *plum_native_constant_type(const PlumNativeConstant *k) {
    return k->kind == PLUM_NATIVE_INT ? "int" : k->kind == PLUM_NATIVE_STR ? "str" : "float";
}

/* A function's number: its module's place times 256, plus its own. */
int plum_native_id(const PlumNativeFunction *fn) {
    for (size_t m = 0; m < MODULE_COUNT; m++) {
        const PlumNativeModule *mod = modules[m];
        if (fn >= mod->functions && fn < mod->functions + mod->function_count) {
            return (int)(m * 256 + (size_t)(fn - mod->functions));
        }
    }
    return -1;
}

const PlumNativeFunction *plum_native_by_id(int id) {
    size_t m = (size_t)id / 256, f = (size_t)id % 256;
    if (id < 0 || m >= MODULE_COUNT || f >= modules[m]->function_count) {
        return NULL;
    }
    return &modules[m]->functions[f];
}

bool plum_native_takes_self(const PlumNativeFunction *fn) {
    return strncmp(fn->signature, "(self:", 6) == 0;
}

/* Signatures are short, so a scan for the `num` type is enough. */
static bool is_num_at(const char *type) {
    return strncmp(type, "num", 3) == 0 &&
           (type[3] == '\0' || type[3] == ',' || type[3] == ')' || type[3] == ' ');
}

bool plum_native_param_is_num(const PlumNativeFunction *fn, size_t i) {
    const char *p = strchr(fn->signature, '(');
    size_t at = 0;
    int depth = 0;
    for (p = p != NULL ? p + 1 : fn->signature; *p != '\0' && *p != ')'; p++) {
        if (*p == '[') {
            depth++;
        } else if (*p == ']') {
            depth--;
        } else if (*p == ',' && depth == 0) {
            at++;
        } else if (*p == ':' && depth == 0 && at == i) {
            p++;
            while (*p == ' ') {
                p++;
            }
            return is_num_at(p);
        }
    }
    return false;
}

bool plum_native_result_is_num(const PlumNativeFunction *fn) {
    const char *arrow = strstr(fn->signature, "->");
    if (arrow == NULL) {
        return false;
    }
    arrow += 2;
    while (*arrow == ' ') {
        arrow++;
    }
    return is_num_at(arrow);
}
