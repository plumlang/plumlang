/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The compiler turns a checked program into bytecode. It runs only on a
 * program with no errors, so every name is resolved and every expression
 * has a type; it chooses typed instructions from those types and inserts
 * the int-to-float conversion wherever the checker allowed one.
 *
 * Features still to come in Stage 5 (methods, kinds, match, modules,
 * tasks) are reported as not supported yet (E0601).
 */
#ifndef PLUM_COMPILER_COMPILER_H
#define PLUM_COMPILER_COMPILER_H

#include "diag/diag.h"
#include "parser/ast.h"
#include "util/intern.h"
#include "vm/value.h"

/* A coverage probe: a statement on `line` of module number `module` (an
 * index into the modules given to plum_compile_modules). */
typedef struct PlumCoverProbe {
    uint32_t module;
    uint32_t line;
} PlumCoverProbe;

typedef struct PlumCompiled {
    PlumFunction *main; /* the top level; NULL if there were errors */
    int global_count;   /* module variables and functions */
    /* The built-in error trees, for the errors the VM itself raises. */
    PlumTreeInfo *errors[PLUM_ERROR_COUNT];
    PlumFunction **methods; /* every tree's methods; trees' tables point into these */
    int method_count;
    int to_str;           /* the method number of to_str, which printing an object calls */
    int equals;           /* of equals, which lists of objects compare items with */
    int compare;          /* of compare, which sorting objects calls */
    int to_str_precision; /* of to_str_precision, for "{x:.2}" on an object */
    /* The coverage probes of the modules compiled with `cover`: probe n is
     * the COVER instruction with operand n, counted in
     * PlumRunOptions.cover_hits[n]. None (NULL) without such modules. */
    PlumCoverProbe *probes;
    size_t probe_count;
} PlumCompiled;

PlumCompiled plum_compile(const PlumProgram *program, PlumInterner *names, PlumDiagList *diags);

/* One module of a program: its syntax tree, where its errors go, its
 * file (NULL for the program's own), and whether to count its lines. */
typedef struct PlumCompileModule {
    const PlumProgram *program;
    PlumDiagList *diags;
    const char *path;
    /* Put a COVER instruction before each statement, to count which lines
     * run (plum test --coverage). Small functions aren't inlined then, so
     * that their lines are counted too. */
    bool cover;
} PlumCompileModule;

/* A program of several modules, imports first and the program's own file
 * last; each module's top-level code runs once, in that order. */
PlumCompiled plum_compile_modules(const PlumCompileModule *modules, size_t count,
                                  PlumInterner *names);
void plum_compiled_free(PlumCompiled *compiled);

/*
 * The REPL compiles one entry at a time, keeping global slots, trees and
 * methods from one entry to the next.
 */
typedef struct PlumReplCompiler PlumReplCompiler;

PlumReplCompiler *plum_repl_compiler_new(PlumInterner *names);

/*
 * Compile the modules an entry brought (new imports first, the entry
 * last). False after errors, which are in the modules' lists. Otherwise
 * `out` describes the program so far, with out->main the entry's code
 * (the caller releases it); the rest is borrowed from `rc`. With `echo`,
 * an entry that is one expression prints its value and type.
 */
bool plum_repl_compile(PlumReplCompiler *rc, const PlumCompileModule *modules, size_t count,
                       bool echo, PlumCompiled *out);

void plum_repl_compiler_free(PlumReplCompiler *rc);

#endif /* PLUM_COMPILER_COMPILER_H */
