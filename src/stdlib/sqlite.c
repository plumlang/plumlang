/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * plum.sqlite: the part of the sqlite module written in C (internal), over
 * the SQLite library vendored in vendor/sqlite. The module itself, with
 * its Database, Statement and SqlError trees, is written in Plumlang
 * (src/stdlib/plum/sqlite.plum).
 *
 * Databases and statements are numbers into tables of the running
 * program's own (plum_native_program_data), so a number from another run
 * or isolate, or one already closed, is refused instead of followed. A
 * number holds a slot's place and how many times the slot was used, so a
 * number kept after close() never reaches what took its place.
 *
 * SQL errors don't throw here: the call gives 0 (or -1 from step), keeps
 * SQLite's code and message, and the Plumlang side throws an SqlError
 * with them (error_code, error_message). Misuse throws a ValueError at
 * once: a closed database, a parameter of the wrong type or number.
 *
 * Values are bound only as parameters (sqlite3_bind_*), never written into
 * the SQL, so text can't change what a statement does.
 *
 * Built with PLUM_NO_SQLITE (make SQLITE=0, the WebAssembly build) the
 * functions are still here, for the type checker, but available() is bad
 * and the rest throw.
 */
#include "stdlib/native.h"
#include "stdlib/platform.h"
#include "util/alloc.h"
#include "vm/table.h"

#include <stdint.h>
#include <string.h>

#if !defined(PLUM_NO_SQLITE)
#include "sqlite3.h"
#endif

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

#if defined(PLUM_NO_SQLITE)

static bool sq_available(ARGS) {
    (void)n, (void)args, (void)argc;
    *result = plum_bool(false);
    return true;
}

static bool sq_version(ARGS) {
    (void)n, (void)args, (void)argc;
    *result = plum_str_value("", 0);
    return true;
}

static bool sq_unavailable(ARGS) {
    (void)args, (void)argc, (void)result;
    return plum_native_throw(n, PLUM_ERROR_ERROR,
                             "sqlite: this plum was built without SQLite (make SQLITE=0, or the "
                             "WebAssembly build)");
}

#define sq_open            sq_unavailable
#define sq_close           sq_unavailable
#define sq_prepare         sq_unavailable
#define sq_script          sq_unavailable
#define sq_bind            sq_unavailable
#define sq_step            sq_unavailable
#define sq_row             sq_unavailable
#define sq_reset           sq_unavailable
#define sq_finalize        sq_unavailable
#define sq_columns         sq_unavailable
#define sq_changes         sq_unavailable
#define sq_total_changes   sq_unavailable
#define sq_last_insert_id  sq_unavailable
#define sq_in_transaction  sq_unavailable
#define sq_own_transaction sq_unavailable
#define sq_error_code      sq_unavailable
#define sq_error_message   sq_unavailable

#else

/* A slot of a table: what it holds (NULL when free) and its use count. */
typedef struct DbSlot {
    sqlite3 *db;
    uint32_t uses;
    double timeout;   /* how long to wait for a lock, in seconds */
    uint64_t tx_task; /* the task whose transaction is open; 0: none */
} DbSlot;

typedef struct StmtSlot {
    sqlite3_stmt *stmt;
    int64_t db; /* the number of its database */
    uint32_t uses;
} StmtSlot;

typedef struct State {
    DbSlot *dbs;
    size_t db_len, db_cap;
    StmtSlot *stmts;
    size_t stmt_len, stmt_cap;
    int err_code;  /* the last SQL error: SQLite's extended result code */
    char *err_msg; /* and its message */
} State;

static const char state_key = 0;

static void state_free(void *ptr) {
    State *s = ptr;
    for (size_t i = 0; i < s->stmt_len; i++) {
        if (s->stmts[i].stmt != NULL) {
            sqlite3_finalize(s->stmts[i].stmt);
        }
    }
    for (size_t i = 0; i < s->db_len; i++) {
        if (s->dbs[i].db != NULL) {
            sqlite3_close_v2(s->dbs[i].db);
        }
    }
    plum_free(s->stmts);
    plum_free(s->dbs);
    plum_free(s->err_msg);
    plum_free(s);
}

static State *state_of(PlumNative *n) {
    void **slot = plum_native_program_data(n, &state_key, state_free);
    if (*slot == NULL) {
        *slot = plum_alloc_zeroed(1, sizeof(State));
    }
    return *slot;
}

/* A number for slot `i` used `uses` times: the slot in the low 32 bits
 * (counting from 1, so 0 is never a number), the uses above them. */
static int64_t number_of(size_t i, uint32_t uses) {
    return (int64_t)(((uint64_t)(uses & 0x7FFFFFFFu) << 32) | (uint64_t)(i + 1));
}

static bool slot_of(int64_t number, size_t len, size_t *i, uint32_t *uses) {
    if (number <= 0) {
        return false;
    }
    uint64_t low = (uint64_t)number & 0xFFFFFFFFu;
    if (low == 0 || low > len) {
        return false;
    }
    *i = (size_t)(low - 1);
    *uses = (uint32_t)((uint64_t)number >> 32);
    return true;
}

/* The open database numbered `number`, or NULL. */
static DbSlot *db_slot(State *s, int64_t number) {
    size_t i;
    uint32_t uses;
    if (!slot_of(number, s->db_len, &i, &uses) || s->dbs[i].db == NULL ||
        (s->dbs[i].uses & 0x7FFFFFFFu) != uses) {
        return NULL;
    }
    return &s->dbs[i];
}

static sqlite3 *db_arg(PlumNative *n, State *s, PlumValue v) {
    DbSlot *slot = db_slot(s, plum_as_int(v));
    if (slot == NULL) {
        plum_native_throw(n, PLUM_ERROR_VALUE, "sqlite: the database is closed");
        return NULL;
    }
    return slot->db;
}

static StmtSlot *stmt_arg(PlumNative *n, State *s, PlumValue v) {
    size_t i;
    uint32_t uses;
    if (!slot_of(plum_as_int(v), s->stmt_len, &i, &uses) || s->stmts[i].stmt == NULL ||
        (s->stmts[i].uses & 0x7FFFFFFFu) != uses) {
        plum_native_throw(n, PLUM_ERROR_VALUE,
                          "sqlite: the statement is closed (or its database is)");
        return NULL;
    }
    return &s->stmts[i];
}

/* Keep the error SQLite has for `db` (or `code` and `fallback` without
 * one), for error_code and error_message. */
static void keep_error(State *s, sqlite3 *db, int code, const char *fallback) {
    const char *msg = db != NULL ? sqlite3_errmsg(db) : fallback;
    if (db != NULL) {
        code = sqlite3_extended_errcode(db);
    }
    if (msg == NULL) {
        msg = sqlite3_errstr(code);
    }
    int offset = db != NULL ? sqlite3_error_offset(db) : -1;
    char text[64] = "";
    if (offset >= 0) {
        snprintf(text, sizeof text, " (at byte %d of the SQL)", offset);
    }
    size_t len = strlen(msg) + strlen(text) + 1;
    char *copy = plum_alloc(len);
    snprintf(copy, len, "%s%s", msg, text);
    plum_free(s->err_msg);
    s->err_msg = copy;
    s->err_code = code;
}

/*
 * Tasks share a connection, but a transaction is one task's: while it is
 * open, a statement from another task would join it (and be undone by its
 * rollback). So before running SQL, wait for another task's transaction to
 * end, letting the tasks run meanwhile, for at most the connection's
 * timeout. 1: go on; 0: waiting (return false: the call is made again);
 * -1: the time ran out (an SQL error, BUSY, kept for error_message).
 */
static int take_turn(PlumNative *n, State *s, DbSlot *slot) {
    uint64_t me = plum_native_task_id(n);
    for (;;) {
        if (sqlite3_get_autocommit(slot->db)) {
            slot->tx_task = 0;
        }
        if (slot->tx_task == 0 || slot->tx_task == me) {
            return 1;
        }
        double now = plum_os_monotonic();
        void **state = plum_native_call_state(n, plum_free);
        if (*state == NULL) {
            double *deadline = plum_alloc(sizeof *deadline);
            *deadline = now + slot->timeout;
            *state = deadline;
        }
        if (now >= *(const double *)*state) {
            char text[160];
            snprintf(text, sizeof text,
                     "another task's transaction on this connection is still open after %g "
                     "seconds",
                     slot->timeout);
            keep_error(s, NULL, SQLITE_BUSY, text);
            return -1;
        }
        if (!plum_native_sleep(n, 0.001)) {
            return 0;
        }
    }
}

/* After running SQL: a transaction the call opened is its task's. */
static void note_turn(PlumNative *n, DbSlot *slot) {
    if (slot->db == NULL || sqlite3_get_autocommit(slot->db)) {
        slot->tx_task = 0;
    } else if (slot->tx_task == 0) {
        slot->tx_task = plum_native_task_id(n);
    }
}

/* ---- Opening and closing ------------------------------------------ */

static bool sq_available(ARGS) {
    (void)n, (void)args, (void)argc;
    *result = plum_bool(true);
    return true;
}

static bool sq_version(ARGS) {
    (void)n, (void)args, (void)argc;
    const char *v = sqlite3_libversion();
    *result = plum_str_value(v, strlen(v));
    return true;
}

/*
 * open(path, readonly, create, timeout) -> int: the database's number, or
 * 0 if it can't be opened (error_code and error_message say why). ":memory:"
 * is a database in memory, new each time.
 */
static bool sq_open(ARGS) {
    (void)argc;
    State *s = state_of(n);
    const PlumString *path = plum_as_string(args[0]);
    bool readonly = plum_as_bool(args[1]);
    bool create = plum_as_bool(args[2]);
    double timeout = plum_num(args[3]);
    if (memchr(path->chars, '\0', path->len) != NULL) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "sqlite.open: the path has a zero byte");
    }
    if (path->len == 0) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "sqlite.open: the path is empty; use \":memory:\" for a database "
                                 "in memory");
    }
    if (!(timeout >= 0 && timeout <= 86400)) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "sqlite.open: the timeout must be 0 to 86400 seconds, not %g",
                                 timeout);
    }
    /* No URI file names (file:...?mode=...): a path is a path. */
    int flags = SQLITE_OPEN_EXRESCODE | SQLITE_OPEN_NOMUTEX |
                (readonly ? SQLITE_OPEN_READONLY
                          : SQLITE_OPEN_READWRITE | (create ? SQLITE_OPEN_CREATE : 0));
    sqlite3 *db = NULL;
    int rc = sqlite3_open_v2(path->chars, &db, flags, NULL);
    if (rc != SQLITE_OK) {
        keep_error(s, db, rc, "out of memory");
        sqlite3_close_v2(db);
        *result = plum_int(0);
        return true;
    }
    /* Refuse what a crafted database file could use against the program:
     * writes to the schema by hand, and SQL functions run from its schema
     * (triggers, views) that have side effects. */
    sqlite3_db_config(db, SQLITE_DBCONFIG_DEFENSIVE, 1, (int *)NULL);
    sqlite3_db_config(db, SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, (int *)NULL);
    sqlite3_busy_timeout(db, (int)(timeout * 1000));

    size_t i = 0;
    while (i < s->db_len && s->dbs[i].db != NULL) {
        i++;
    }
    if (i == s->db_len) {
        if (s->db_len == s->db_cap) {
            s->db_cap = s->db_cap == 0 ? 4 : s->db_cap * 2;
            s->dbs = plum_realloc_array(s->dbs, s->db_cap, sizeof *s->dbs);
        }
        s->dbs[s->db_len++] = (DbSlot){NULL, 0, 0, 0};
    }
    s->dbs[i].db = db;
    s->dbs[i].timeout = timeout;
    s->dbs[i].tx_task = 0;
    s->dbs[i].uses++;
    *result = plum_int(number_of(i, s->dbs[i].uses));
    return true;
}

static void stmt_drop(StmtSlot *st) {
    sqlite3_finalize(st->stmt);
    st->stmt = NULL;
    st->db = 0;
}

/* close(db): finalize its statements and close it. Closing again is fine. */
static bool sq_close(ARGS) {
    (void)argc;
    State *s = state_of(n);
    size_t i;
    uint32_t uses;
    int64_t number = plum_as_int(args[0]);
    *result = plum_none();
    if (!slot_of(number, s->db_len, &i, &uses) || s->dbs[i].db == NULL ||
        (s->dbs[i].uses & 0x7FFFFFFFu) != uses) {
        return true;
    }
    for (size_t k = 0; k < s->stmt_len; k++) {
        if (s->stmts[k].stmt != NULL && s->stmts[k].db == number) {
            stmt_drop(&s->stmts[k]);
        }
    }
    /* _v2: anything left (there shouldn't be) is freed when it is done. */
    sqlite3_close_v2(s->dbs[i].db);
    s->dbs[i].db = NULL;
    return true;
}

/* ---- Statements --------------------------------------------------- */

static bool only_space(const char *p, const char *end) {
    /* What sqlite3_prepare leaves after the last statement: blanks and
     * comments, which prepare skips; anything else is another statement. */
    while (p < end) {
        if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '\f' || *p == ';') {
            p++;
        } else if (p + 1 < end && p[0] == '-' && p[1] == '-') {
            while (p < end && *p != '\n') {
                p++;
            }
        } else if (p + 1 < end && p[0] == '/' && p[1] == '*') {
            const char *close = NULL;
            for (const char *q = p + 2; q + 1 < end; q++) {
                if (q[0] == '*' && q[1] == '/') {
                    close = q;
                    break;
                }
            }
            p = close != NULL ? close + 2 : end;
        } else {
            return false;
        }
    }
    return true;
}

static bool sql_arg(PlumNative *n, const char *who, PlumValue v) {
    const PlumString *sql = plum_as_string(v);
    if (memchr(sql->chars, '\0', sql->len) != NULL) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "%s: the SQL has a zero byte", who);
    }
    if (sql->len >= (size_t)INT32_MAX) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "%s: the SQL is too long", who);
    }
    return true;
}

/*
 * prepare(db, sql, who) -> int: the statement's number, or 0 for an SQL
 * error. One statement only: SQL with more after it is a ValueError
 * naming `who` (execute_script runs several).
 */
static bool sq_prepare(ARGS) {
    (void)argc;
    State *s = state_of(n);
    sqlite3 *db = db_arg(n, s, args[0]);
    const char *who = plum_as_string(args[2])->chars;
    if (db == NULL || !sql_arg(n, who, args[1])) {
        return false;
    }
    const PlumString *sql = plum_as_string(args[1]);
    sqlite3_stmt *stmt = NULL;
    const char *tail = NULL;
    int rc = sqlite3_prepare_v2(db, sql->chars, (int)sql->len + 1, &stmt, &tail);
    if (rc != SQLITE_OK) {
        keep_error(s, db, rc, NULL);
        *result = plum_int(0);
        return true;
    }
    if (stmt == NULL) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "%s: the SQL has no statement in it", who);
    }
    if (tail != NULL && !only_space(tail, sql->chars + sql->len)) {
        sqlite3_finalize(stmt);
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the SQL has more than one statement; give one at a time, "
                                 "or use execute_script for several without parameters",
                                 who);
    }
    size_t i = 0;
    while (i < s->stmt_len && s->stmts[i].stmt != NULL) {
        i++;
    }
    if (i == s->stmt_len) {
        if (s->stmt_len == s->stmt_cap) {
            s->stmt_cap = s->stmt_cap == 0 ? 8 : s->stmt_cap * 2;
            s->stmts = plum_realloc_array(s->stmts, s->stmt_cap, sizeof *s->stmts);
        }
        s->stmts[s->stmt_len++] = (StmtSlot){NULL, 0, 0};
    }
    s->stmts[i].stmt = stmt;
    s->stmts[i].db = plum_as_int(args[0]);
    s->stmts[i].uses++;
    *result = plum_int(number_of(i, s->stmts[i].uses));
    return true;
}

/* script(db, sql) -> bool: run every statement, with no parameters; bad
 * for an SQL error (the statements before it stay done). */
static bool sq_script(ARGS) {
    (void)argc;
    State *s = state_of(n);
    sqlite3 *db = db_arg(n, s, args[0]);
    if (db == NULL || !sql_arg(n, "sqlite.execute_script", args[1])) {
        return false;
    }
    DbSlot *slot = db_slot(s, plum_as_int(args[0]));
    int turn = take_turn(n, s, slot);
    if (turn == 0) {
        return false; /* other tasks run meanwhile */
    }
    if (turn < 0) {
        *result = plum_bool(false);
        return true;
    }
    const char *sql = plum_as_string(args[1])->chars;
    int rc = sqlite3_exec(db, sql, NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        keep_error(s, db, rc, NULL);
    }
    note_turn(n, slot);
    *result = plum_bool(rc == SQLITE_OK);
    return true;
}

static bool sq_finalize(ARGS) {
    (void)argc;
    State *s = state_of(n);
    size_t i;
    uint32_t uses;
    *result = plum_none();
    if (slot_of(plum_as_int(args[0]), s->stmt_len, &i, &uses) && s->stmts[i].stmt != NULL &&
        (s->stmts[i].uses & 0x7FFFFFFFu) == uses) {
        stmt_drop(&s->stmts[i]);
    }
    return true;
}

/* A value's type, as messages name it ("an int"). */
static const char *type_name(PlumValue v) {
    switch (plum_value_type(v)) {
    case PLUM_VAL_NONE:
        return "none";
    case PLUM_VAL_BOOL:
        return "a bool";
    case PLUM_VAL_INT:
        return "an int";
    case PLUM_VAL_FLOAT:
        return "a float";
    case PLUM_VAL_OBJ:
        break;
    }
    switch ((PlumObjType)plum_as_obj(v)->type) {
    case PLUM_OBJ_STRING:
        return "a str";
    case PLUM_OBJ_LIST:
        return "a list";
    case PLUM_OBJ_MAP:
        return plum_as_table(v)->is_set ? "a set" : "a map";
    case PLUM_OBJ_TUPLE:
        return "a tuple";
    case PLUM_OBJ_OBJECT:
        return "a tree object";
    case PLUM_OBJ_JSON_NULL:
        return "null";
    default:
        return "a value of another type";
    }
}

/* Bind one value to parameter `i` (from 1); `name` is for messages. */
static bool bind_one(PlumNative *n, sqlite3_stmt *stmt, int i, const char *name, PlumValue v) {
    int rc;
    switch (plum_value_type(v)) {
    case PLUM_VAL_NONE:
        rc = sqlite3_bind_null(stmt, i);
        break;
    case PLUM_VAL_BOOL:
        rc = sqlite3_bind_int(stmt, i, plum_as_bool(v) ? 1 : 0);
        break;
    case PLUM_VAL_INT:
        rc = sqlite3_bind_int64(stmt, i, (sqlite3_int64)plum_as_int(v));
        break;
    case PLUM_VAL_FLOAT:
        rc = sqlite3_bind_double(stmt, i, plum_as_float(v));
        break;
    default:
        if (plum_is_json_null(v)) {
            /* none inside the Json parameters is JSON null: SQL NULL */
            rc = sqlite3_bind_null(stmt, i);
            break;
        }
        if (plum_is_obj(v, PLUM_OBJ_STRING)) {
            const PlumString *str = plum_as_string(v);
            rc = sqlite3_bind_text64(stmt, i, str->chars, (sqlite3_uint64)str->len,
                                     SQLITE_TRANSIENT, SQLITE_UTF8);
            break;
        }
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "sqlite: parameter %s is %s; a parameter is an int, float, "
                                 "str, bool or none",
                                 name, type_name(v));
    }
    if (rc != SQLITE_OK) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "sqlite: parameter %s: %s", name,
                                 sqlite3_errstr(rc));
    }
    return true;
}

/* bind(st, params): reset the statement and bind a list (by position) or
 * a map (by name, without the :, @ or $). */
static bool sq_bind(ARGS) {
    (void)argc;
    State *s = state_of(n);
    StmtSlot *st = stmt_arg(n, s, args[0]);
    if (st == NULL) {
        return false;
    }
    sqlite3_stmt *stmt = st->stmt;
    sqlite3_reset(stmt);
    sqlite3_clear_bindings(stmt);
    PlumValue params = args[1];
    int count = sqlite3_bind_parameter_count(stmt);
    *result = plum_none();
    if (plum_is_none(params) || plum_is_json_null(params)) {
        if (count > 0) {
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "sqlite: the statement has %d parameter%s but none were given",
                                     count, count == 1 ? "" : "s");
        }
        return true;
    }
    if (plum_is_obj(params, PLUM_OBJ_LIST)) {
        const PlumList *list = plum_as_list(params);
        if (list->len != (size_t)count) {
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "sqlite: the statement has %d parameter%s but %zu were given",
                                     count, count == 1 ? "" : "s", list->len);
        }
        for (int i = 1; i <= count; i++) {
            char name[24];
            snprintf(name, sizeof name, "%d", i);
            if (!bind_one(n, stmt, i, name, list->items[i - 1])) {
                return false;
            }
        }
        return true;
    }
    if (plum_is_obj(params, PLUM_OBJ_MAP) && !plum_as_table(params)->is_set) {
        const PlumTable *map = plum_as_table(params);
        for (int i = 1; i <= count; i++) {
            const char *name = sqlite3_bind_parameter_name(stmt, i);
            if (name == NULL || name[0] == '?') {
                return plum_native_throw(n, PLUM_ERROR_VALUE,
                                         "sqlite: the statement has ? parameters; give their "
                                         "values as a list, or name them (:name) to use a map");
            }
            PlumValue key = plum_str_value(name + 1, strlen(name + 1));
            PlumValue *value = plum_table_find(map, key);
            plum_release(key);
            if (value == NULL) {
                return plum_native_throw(n, PLUM_ERROR_VALUE, "sqlite: no value for %s", name);
            }
            if (!bind_one(n, stmt, i, name, *value)) {
                return false;
            }
        }
        /* Every key must name a parameter: a key the SQL doesn't use is a
         * typo, not something to skip. (Counting doesn't do: :a and $a are
         * two parameters with one key.) */
        int64_t pos = 0;
        const PlumTableEntry *e;
        while ((e = plum_table_next(map, &pos)) != NULL) {
            if (!plum_is_obj(e->key, PLUM_OBJ_STRING)) {
                return plum_native_throw(n, PLUM_ERROR_VALUE,
                                         "sqlite: a parameter's name is a str, not %s",
                                         type_name(e->key));
            }
            const PlumString *k = plum_as_string(e->key);
            if (memchr(k->chars, '\0', k->len) != NULL) {
                return plum_native_throw(n, PLUM_ERROR_VALUE,
                                         "sqlite: a parameter's name has a zero byte");
            }
            char *name = plum_alloc(k->len + 2);
            memcpy(name + 1, k->chars, k->len);
            name[k->len + 1] = '\0';
            bool found = false;
            for (const char *p = ":@$"; *p != '\0' && !found; p++) {
                name[0] = *p;
                found = sqlite3_bind_parameter_index(stmt, name) > 0;
            }
            plum_free(name);
            if (!found) {
                return plum_native_throw(n, PLUM_ERROR_VALUE,
                                         "sqlite: the statement has no parameter named %.200s",
                                         k->chars);
            }
        }
        return true;
    }
    return plum_native_throw(n, PLUM_ERROR_VALUE,
                             "sqlite: parameters are a list (for ?) or a map (for :name), not "
                             "%s",
                             type_name(params));
}

/* step(st) -> int: 1 when a row is ready (row() gives it), 0 when the
 * statement is done, -1 for an SQL error. */
static bool sq_step(ARGS) {
    (void)argc;
    State *s = state_of(n);
    StmtSlot *st = stmt_arg(n, s, args[0]);
    if (st == NULL) {
        return false;
    }
    DbSlot *slot = db_slot(s, st->db);
    int turn = slot != NULL ? take_turn(n, s, slot) : 1;
    if (turn == 0) {
        return false; /* other tasks run meanwhile */
    }
    if (turn < 0) {
        sqlite3_reset(st->stmt);
        *result = plum_int(-1);
        return true;
    }
    int rc = sqlite3_step(st->stmt);
    if (rc == SQLITE_ROW) {
        *result = plum_int(1);
    } else if (rc == SQLITE_DONE) {
        *result = plum_int(0);
    } else {
        keep_error(s, sqlite3_db_handle(st->stmt), rc, NULL);
        sqlite3_reset(st->stmt);
        *result = plum_int(-1);
    }
    if (slot != NULL) {
        note_turn(n, slot);
    }
    return true;
}

/* A column of the current row as a Plumlang value: NULL is a JSON null
 * (a row is a map of Json), an INTEGER an int, a REAL a float, TEXT and
 * BLOB a str. */
static bool column_value(PlumNative *n, sqlite3_stmt *stmt, int i, PlumValue *out) {
    switch (sqlite3_column_type(stmt, i)) {
    case SQLITE_INTEGER:
        *out = plum_int((int64_t)sqlite3_column_int64(stmt, i));
        return true;
    case SQLITE_FLOAT:
        *out = plum_float(sqlite3_column_double(stmt, i));
        return true;
    case SQLITE_TEXT:
    case SQLITE_BLOB: {
        const void *bytes = sqlite3_column_type(stmt, i) == SQLITE_TEXT
                                ? (const void *)sqlite3_column_text(stmt, i)
                                : sqlite3_column_blob(stmt, i);
        size_t len = (size_t)sqlite3_column_bytes(stmt, i);
        if (len > PLUM_MAX_STRING) {
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "sqlite: a value of %zu bytes is longer than a str can be",
                                     len);
        }
        *out = plum_str_value(bytes != NULL ? bytes : "", bytes != NULL ? len : 0);
        return true;
    }
    default:
        *out = plum_json_null();
        return true;
    }
}

/* row(st) -> map[str, Json]: the current row, column name to value. */
static bool sq_row(ARGS) {
    (void)argc;
    State *s = state_of(n);
    StmtSlot *st = stmt_arg(n, s, args[0]);
    if (st == NULL) {
        return false;
    }
    int count = sqlite3_data_count(st->stmt);
    PlumTable *row = plum_native_new_map(n);
    PlumValue map = plum_obj(&row->obj);
    for (int i = 0; i < count; i++) {
        const char *name = sqlite3_column_name(st->stmt, i);
        PlumValue value;
        if (!column_value(n, st->stmt, i, &value)) {
            plum_release(map);
            return false;
        }
        if (name == NULL) {
            name = "";
        }
        plum_table_put(row, plum_str_value(name, strlen(name)), value);
    }
    *result = map;
    return true;
}

/* reset(st): ready to run again, its parameters cleared. */
static bool sq_reset(ARGS) {
    (void)argc;
    State *s = state_of(n);
    StmtSlot *st = stmt_arg(n, s, args[0]);
    if (st == NULL) {
        return false;
    }
    sqlite3_reset(st->stmt);
    sqlite3_clear_bindings(st->stmt);
    *result = plum_none();
    return true;
}

/* columns(st) -> list[str]: the names of the columns it gives. */
static bool sq_columns(ARGS) {
    (void)argc;
    State *s = state_of(n);
    StmtSlot *st = stmt_arg(n, s, args[0]);
    if (st == NULL) {
        return false;
    }
    int count = sqlite3_column_count(st->stmt);
    PlumList *list = plum_list_new((size_t)count);
    for (int i = 0; i < count; i++) {
        const char *name = sqlite3_column_name(st->stmt, i);
        name = name != NULL ? name : "";
        plum_list_push(list, plum_str_value(name, strlen(name)));
    }
    *result = plum_obj(&list->obj);
    return true;
}

/* ---- About a database --------------------------------------------- */

static bool sq_changes(ARGS) {
    (void)argc;
    sqlite3 *db = db_arg(n, state_of(n), args[0]);
    if (db == NULL) {
        return false;
    }
    *result = plum_int((int64_t)sqlite3_changes64(db));
    return true;
}

static bool sq_total_changes(ARGS) {
    (void)argc;
    sqlite3 *db = db_arg(n, state_of(n), args[0]);
    if (db == NULL) {
        return false;
    }
    *result = plum_int((int64_t)sqlite3_total_changes64(db));
    return true;
}

static bool sq_last_insert_id(ARGS) {
    (void)argc;
    sqlite3 *db = db_arg(n, state_of(n), args[0]);
    if (db == NULL) {
        return false;
    }
    *result = plum_int((int64_t)sqlite3_last_insert_rowid(db));
    return true;
}

static bool sq_in_transaction(ARGS) {
    (void)argc;
    sqlite3 *db = db_arg(n, state_of(n), args[0]);
    if (db == NULL) {
        return false;
    }
    *result = plum_bool(sqlite3_get_autocommit(db) == 0);
    return true;
}

/* Is a transaction open that this task opened? */
static bool sq_own_transaction(ARGS) {
    (void)argc;
    State *s = state_of(n);
    if (db_arg(n, s, args[0]) == NULL) {
        return false;
    }
    DbSlot *slot = db_slot(s, plum_as_int(args[0]));
    note_turn(n, slot);
    *result = plum_bool(slot->tx_task == plum_native_task_id(n));
    return true;
}

static bool sq_error_code(ARGS) {
    (void)args, (void)argc;
    *result = plum_int(state_of(n)->err_code);
    return true;
}

static bool sq_error_message(ARGS) {
    (void)args, (void)argc;
    const char *msg = state_of(n)->err_msg;
    msg = msg != NULL ? msg : "";
    *result = plum_str_value(msg, strlen(msg));
    return true;
}

#endif /* PLUM_NO_SQLITE */

static const PlumNativeFunction functions[] = {
    {"available", "() -> bool", sq_available, "is SQLite built into this plum?"},
    {"version", "() -> str", sq_version, "the version of SQLite built in; \"\" without it"},
    {"open", "(path: str, readonly: bool, create: bool, timeout: float) -> int", sq_open,
     "open a database; its number, or 0 for an error"},
    {"close", "(db: int)", sq_close, "close a database and its statements"},
    {"prepare", "(db: int, sql: str, who: str) -> int", sq_prepare,
     "prepare one statement; its number, or 0 for an error"},
    {"script", "(db: int, sql: str) -> bool", sq_script,
     "run statements without parameters; bad for an error"},
    {"bind", "(st: int, params: Json)", sq_bind, "reset a statement and bind its parameters"},
    {"step", "(st: int) -> int", sq_step, "run to the next row: 1 a row, 0 done, -1 an error"},
    {"row", "(st: int) -> map[str, Json]", sq_row, "the current row"},
    {"reset", "(st: int)", sq_reset, "reset a statement and clear its parameters"},
    {"finalize", "(st: int)", sq_finalize, "free a statement"},
    {"columns", "(st: int) -> list[str]", sq_columns, "the names of a statement's columns"},
    {"changes", "(db: int) -> int", sq_changes, "rows changed by the last statement"},
    {"total_changes", "(db: int) -> int", sq_total_changes,
     "rows changed since the database was opened"},
    {"last_insert_id", "(db: int) -> int", sq_last_insert_id, "the rowid of the last insert"},
    {"in_transaction", "(db: int) -> bool", sq_in_transaction, "is a transaction open?"},
    {"own_transaction", "(db: int) -> bool", sq_own_transaction,
     "is a transaction open that this task opened?"},
    {"error_code", "() -> int", sq_error_code, "the last SQL error's extended result code"},
    {"error_message", "() -> str", sq_error_message, "the last SQL error's message"},
};

const PlumNativeModule plum_module_sqlite_core = {
    "plum.sqlite", "SQLite, for the sqlite module (internal)",
    functions,     sizeof functions / sizeof functions[0],
    NULL,          0,
};
