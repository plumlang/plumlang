/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * What the language server knows about one open file: the file and the
 * modules it imports, lexed, parsed, resolved and type-checked (never
 * compiled or run), and the questions an editor asks about it.
 *
 * The checks run as `plum check` runs them, into each module's
 * diagnostics, so the editor shows the same errors with the same codes
 * and messages. Where `plum check` stops at the first module with errors,
 * the server carries on into a scratch list it throws away: the names in
 * a half-typed file still resolve, and its types are still known when
 * nothing is unresolved, for hover, definition and completion.
 *
 * No table is kept for the editor while checking: the resolver already
 * links each name in the syntax tree to its symbol (which knows where it
 * is declared), and the type checker gives each expression and symbol its
 * type. The questions are answered by walking the checked tree, so
 * checking for `plum run` costs exactly what it did.
 */
#ifndef PLUM_LSP_ANALYSIS_H
#define PLUM_LSP_ANALYSIS_H

#include "lsp/json.h"
#include "module/loader.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct PlumLspAnalysis {
    PlumModules modules;
    PlumModule **order; /* imports first, the file itself last */
    size_t count;
    PlumModule *main;
} PlumLspAnalysis;

/*
 * Check the file `path` with the text `text` (copied). Imported files are
 * read with `read` (NULL: from disk).
 */
PlumLspAnalysis *plum_lsp_analyze(const char *path, const char *text, size_t len,
                                  PlumModuleReader read, void *read_ctx);
void plum_lsp_analysis_free(PlumLspAnalysis *a);

/* Does the analysis include the file `path` (the file itself or an import)? */
bool plum_lsp_analysis_uses(const PlumLspAnalysis *a, const char *path);

/* How the answers name files: the URI of a module's path (malloc'd), or
 * NULL for one with none (the standard library's own modules). */
typedef struct PlumLspNamer {
    char *(*uri)(void *ctx, const char *path);
    void *ctx;
} PlumLspNamer;

/* Write a module's diagnostics as an array of LSP Diagnostic objects. */
void plum_lsp_write_diagnostics(PlumJsonWriter *w, const PlumModule *m);

/* The answers, written as the result of the request (null when none). */
void plum_lsp_hover(PlumJsonWriter *w, const PlumLspAnalysis *a, size_t offset);
void plum_lsp_definition(PlumJsonWriter *w, const PlumLspAnalysis *a, size_t offset,
                         const PlumLspNamer *namer);
/* Go to type definition: the tree, trait or kind of the type of what is
 * at `offset` (a Location, or Location[] for `(Box, Light)`; null when
 * it is none of those). A type's own name goes to itself, a case to its
 * kind, a function to its result's type. */
void plum_lsp_type_definition(PlumJsonWriter *w, const PlumLspAnalysis *a, size_t offset,
                              const PlumLspNamer *namer);
void plum_lsp_document_symbols(PlumJsonWriter *w, const PlumLspAnalysis *a);
/*
 * What references and rename are about: a declaration, named by the file
 * declaring it and the place of the declared name there. The same thing
 * found while checking another file has the same place, so the answers
 * hold across files, each checked on its own.
 */
typedef struct PlumLspTarget {
    char *path;              /* the declaring file (malloc'd) */
    size_t start, end;       /* the declared name in it; 0, 0 for a file module */
    char *name;              /* the declared name (malloc'd); NULL for a file module */
    size_t at_start, at_end; /* the name at the offset asked about */
    char no_rename[160];     /* why it can't be renamed, or "" */
} PlumLspTarget;

/* The declaration the name at `offset` stands for. False when there is
 * none to look for (a keyword, a built-in, nothing there), with the
 * reason in t->no_rename. */
bool plum_lsp_target(const PlumLspAnalysis *a, size_t offset, PlumLspTarget *t);
void plum_lsp_target_free(PlumLspTarget *t);

/*
 * The call hierarchy: functions and methods (nested functions too), and
 * the calls between them. A call at a file's top level comes from an
 * item of kind File for the file.
 *
 * prepare: the CallHierarchyItem[] for the function or method at
 * `offset`, or null. incoming: a CallHierarchyIncomingCall for each
 * function or method of the analysis's own file that calls `t` (a target
 * from plum_lsp_target), and one for its top level, written into an
 * array the caller has opened, so that the calls of every file of the
 * package go into one answer. outgoing: the CallHierarchyOutgoingCall[]
 * of the function or method whose name is at `offset` in the analysis's
 * own file, or, with `file`, of its top level.
 */
void plum_lsp_prepare_call_hierarchy(PlumJsonWriter *w, const PlumLspAnalysis *a, size_t offset,
                                     const PlumLspNamer *namer);
void plum_lsp_incoming_calls(PlumJsonWriter *w, const PlumLspAnalysis *a, const PlumLspTarget *t,
                             const PlumLspNamer *namer);
void plum_lsp_outgoing_calls(PlumJsonWriter *w, const PlumLspAnalysis *a, size_t offset, bool file,
                             const PlumLspNamer *namer);

typedef struct PlumLspRange {
    size_t start, end; /* bytes */
} PlumLspRange;
typedef PLUM_ARRAY(PlumLspRange) PlumLspRanges;

/* Each name in the analysis's own file that stands for `t`, in order;
 * with `declaration`, the declaration's own name too. */
void plum_lsp_references(const PlumLspAnalysis *a, const PlumLspTarget *t, bool declaration,
                         PlumLspRanges *out);

/* Can `name` be declared (a name, not a keyword)? If not, why. */
bool plum_lsp_valid_name(const char *name, size_t len, char *why, size_t size);

/* Completion needs the file's text again, to check it with the name being
 * typed in place of what is there. */
void plum_lsp_completion(PlumJsonWriter *w, const PlumLspAnalysis *a, const char *text, size_t len,
                         size_t offset, PlumModuleReader read, void *read_ctx);

/*
 * The signature of the call whose arguments the offset is in, with the
 * argument there as its active parameter (by position, or by name for a
 * keyword argument). The text is lexed again to find the call, so a call
 * still being typed is found too; it is checked again with its brackets
 * closed when the analysis doesn't have it.
 */
void plum_lsp_signature_help(PlumJsonWriter *w, const PlumLspAnalysis *a, const char *text,
                             size_t len, size_t offset, PlumModuleReader read, void *read_ctx);

/* Semantic tokens: the legend (a SemanticTokensLegend), and the whole
 * file's tokens (SemanticTokens) in the legend's numbers. */
void plum_lsp_semantic_legend(PlumJsonWriter *w);
void plum_lsp_semantic_tokens(PlumJsonWriter *w, const PlumLspAnalysis *a);

/*
 * Inlay hints (an InlayHint[]) for text[start, end]: the type of each
 * name declared without one (`plant n = 3` shows `: int`; also `for`
 * and `if plant` names, the names of a pattern and a lambda's
 * parameters), and the parameter's name before each argument of a call
 * with two or more arguments, unless the argument already says it.
 */
void plum_lsp_inlay_hints(PlumJsonWriter *w, const PlumLspAnalysis *a, size_t start, size_t end);

/*
 * Quick fixes for the file's diagnostics in text[start, end] (a
 * CodeAction[]): "Prefix 'x' with '_'" for W0502 (never used); "Add
 * `seed math`" (or `seed ./name`, for a file beside it) for E0301, an
 * unknown name that is a module; "Change to 'x'" for the name an E0301 or
 * E0305 suggests; the arms a match on a kind misses (E0503); and
 * `.last()` or `[len(xs) - n]` for a negative index (E0430). Edits name
 * the file `uri`.
 */
void plum_lsp_code_actions(PlumJsonWriter *w, const PlumLspAnalysis *a, const char *uri,
                           size_t start, size_t end, PlumModuleReader read, void *read_ctx);

#endif /* PLUM_LSP_ANALYSIS_H */
