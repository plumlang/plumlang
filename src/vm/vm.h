/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The virtual machine: runs compiled bytecode (docs/bytecode.md).
 *
 * A runtime error (integer overflow, division by zero, recursion past the
 * limit, a failed conversion or assertion) ends the program with a message
 * naming the line and the calls that led there, and exit code 1.
 */
#ifndef PLUM_VM_VM_H
#define PLUM_VM_VM_H

#include "compiler/compiler.h"
#include "diag/diag.h"

#include <stdint.h>
#include <stdio.h>

/* Calls deeper than this are a runtime error, not a crash (spec 6.5). */
#define PLUM_MAX_FRAMES 10000

/* How deep native code may call back into Plumlang (to_str while printing,
 * map, filter, ...). Each level also nests the C run loop, so this limit
 * keeps the C stack safe; it is far below what the C stack can take, even
 * with Windows' 1 MB stack. */
#define PLUM_MAX_CALLBACK_DEPTH 100

/* How to run a program. */
typedef struct PlumRunOptions {
    int argc; /* the program's own arguments (os.args) */
    char **argv;
    /* Report tree objects still alive in reference cycles when the program
     * ends (spec 11.3), then free them. */
    bool check_leaks;
    /* Print to `err`, when the program ends, how much memory it used: the
     * peak, the allocations, and the values it made by kind (spec 11.5). */
    bool mem_stats;
    /* Limits for running code no one has read (the fuzz targets,
     * tests/fuzz); not reachable from the command line. 0 means none. Past
     * either one the program stops, as if by exit(1), with a message. */
    uint64_t max_steps; /* calls and backward jumps: bounds the run's time */
    int64_t max_memory; /* bytes in use, checked at each step */
    /* Native functions that reach outside the process (files, the network,
     * running commands, sleeping) throw an IOError instead. */
    bool sandbox;
    /* With sandbox: time.sleep still waits, for this many seconds in all
     * over the run (the browser playground; tasks asleep at the same time
     * wait together). A sleep that would go past it stops the program,
     * like the other limits. 0: sleeping is refused with the rest. */
    double max_sleep;
    /* Foreign functions may call C (plum run --allow-ffi, docs/ffi.md).
     * Without it calling one throws an IOError, and with sandbox always. */
    bool allow_ffi;
    /* Code compiled with coverage probes (PLUM_OP_COVER, plum test
     * --coverage) counts each probe's runs here: cover_count counters,
     * one per probe of PlumCompiled.probes. NULL: the probes count nothing. */
    uint64_t *cover_hits;
    size_t cover_count;
    /* Embedding (include/plum/embed.h): an error that ends a run, a call
     * or an entry (one nothing caught, a deadlock, a limit) is kept for
     * plum_vm_error instead of being printed to `err`. */
    bool keep_errors;
} PlumRunOptions;

/* An error that ended a run, kept with PlumRunOptions.keep_errors. */
typedef struct PlumVMError {
    bool set;
    bool limit;    /* a step, memory or sleep limit stopped the program */
    char kind[64]; /* the error's tree: "ValueError"; "Error" for a deadlock or a limit */
    char *message;
    char *path;    /* the file it happened in */
    uint32_t line; /* 0: not known */
    char *trace;   /* the whole report, as plum run prints it */
} PlumVMError;

/*
 * Run a compiled program. Output from drop goes to `out`, errors to `err`.
 * Returns the exit code: 0, 1 after a runtime error (or a leak found by
 * the leak check), or the code given to exit().
 */
int plum_vm_run(const PlumCompiled *program, const PlumSource *source,
                const PlumRunOptions *options, FILE *out, FILE *err);

/*
 * The REPL: one VM for a whole session, running one entry after another.
 * The globals stay from entry to entry (new ones start as none). Each
 * entry runs until its main task ends; tasks it spawned that are still
 * running carry on while later entries run. `options` must outlive the VM.
 */
typedef struct PlumVM PlumVM;

PlumVM *plum_vm_new(const PlumRunOptions *options, FILE *out, FILE *err);

/*
 * Run an entry: program->main, with the globals and error trees `program`
 * describes. Errors are reported like plum_vm_run's. Returns 0, 1 after
 * an error, or the code given to exit() (then plum_vm_exited is true).
 */
int plum_vm_run_entry(PlumVM *vm, const PlumCompiled *program, const PlumSource *source);

/*
 * Embedding: make each entry and call a whole run, as `plum run` is. When
 * its main task ends, the tasks it spawned take their last turns (spec
 * 12.4) and their errors are its errors; the ones still waiting are
 * stopped. Nothing carries over to the next entry, as it does in the REPL.
 */
void plum_vm_whole_runs(PlumVM *vm);

/* Has a program called exit()? */
bool plum_vm_exited(const PlumVM *vm);

void plum_vm_free(PlumVM *vm);

/* ---- Embedding (src/embed, include/plum/embed.h) ------------------- */

/*
 * Call `fn` (a function or closure value) with `argc` arguments (borrowed)
 * as a session's next entry would run: as its main task, until it ends.
 * The step and memory limits of the options count from zero for each call
 * and entry. Returns 0 with the result's reference in *result (if not
 * NULL), 1 after an error, or the code given to exit().
 */
int plum_vm_call(PlumVM *vm, PlumValue fn, const PlumValue *args, int argc, PlumValue *result);

/* Global slot `slot` (borrowed), if it is set. */
bool plum_vm_global(const PlumVM *vm, int slot, PlumValue *out);

/* The error that ended the last run, entry or call (keep_errors); its
 * `set` is false when there was none. */
const PlumVMError *plum_vm_error(const PlumVM *vm);

/* Where drop, io and the like write from now on. */
void plum_vm_set_output(PlumVM *vm, FILE *out, FILE *err);

/*
 * The host program's own native functions (src/embed): CALL_NATIVE number
 * PLUM_NATIVE_HOST_ID + i calls host->functions[i], which can ask for
 * `ctx` and i with plum_native_host. `host` must outlive the VM; it may
 * gain functions between runs, never lose them.
 */
struct PlumNativeModule;
void plum_vm_set_host(PlumVM *vm, const struct PlumNativeModule *host, void *ctx);

#endif /* PLUM_VM_VM_H */
