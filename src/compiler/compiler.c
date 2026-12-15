/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "compiler/compiler.h"

#include "check/resolve.h"
#include "check/typecheck.h"
#include "check/types.h"
#include "compiler/chunk.h"
#include "stdlib/native.h"
#include "util/alloc.h"
#include "util/array.h"
#include "util/map.h"
#include "vm/methods.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define NO_FORMAT 0xFFFF
#define MAX_SLOTS 0xFFFF

/* An enclosing loop: where continue goes, and jumps to patch at its end. */
/* A try statement being compiled: what leaving it early must undo. */
typedef struct Try {
    struct Try *outer;
    int handlers;            /* TRY instructions still active: 0 to 2 */
    const PlumStmt *finally; /* NULL without finally */
} Try;

typedef struct Loop {
    struct Loop *outer;
    Try *tries;   /* the tries around the loop; break and continue leave the ones inside */
    bool is_for;  /* continue jumps forward to the step (for) or back (while) */
    size_t start; /* while: where continue loops back to */
    PLUM_ARRAY(size_t) breaks;
    PLUM_ARRAY(size_t) continues; /* for loops: patched to the step */
} Loop;

/* The function being compiled. */
/* A variable a closure captures, and where it comes from. */
typedef struct Capture {
    PlumSymbol *sym;
    PlumCapture from;
} Capture;

typedef struct FnState {
    struct FnState *enclosing;
    PlumFunction *fn;
    int depth;     /* the resolver's function depth of its body */
    int next_slot; /* the next free local slot */
    Loop *loop;
    Try *tries;                   /* innermost first */
    PLUM_ARRAY(Capture) captures; /* the outer variables this function uses */
    PlumSymbol *self;             /* a nested function's own name: GET_SELF, not a capture */
    const PlumBranch *decl;       /* a declared function's own declaration; NULL otherwise */
    size_t last_op;               /* where the last instruction written starts */
    /* Per slot: 1 if every variable kept in it has a type whose freeing
     * no program can see, 2 if not (moves.c moves only the first). */
    PLUM_ARRAY(uint8_t) movable;
} FnState;

typedef struct TreeEntry {
    PlumSymbol *sym;
    PlumTreeInfo *info;
} TreeEntry;

typedef struct MethodFn {
    const PlumBranch *decl;
    PlumFunction *fn; /* one reference, owned here until handed to PlumCompiled */
} MethodFn;

typedef struct Compiler {
    PlumDiagList *diags;
    PlumInterner *names;
    PlumMap trees; /* tree name -> PlumTreeInfo*, one per tree for the whole program */
    PLUM_ARRAY(TreeEntry) user_trees; /* the trees above that the program declares */
    PlumMap method_ids;               /* method name -> its number + 1 */
    int method_id_count;
    PLUM_ARRAY(MethodFn) methods; /* every method with a body, compiled */
    /* Every tree the program declares, when it is the whole program (not a
     * REPL entry, which a later one can extend): a call whose method no
     * tree extending the receiver's overrides is then a direct call. */
    PLUM_ARRAY(PlumSymbol *) program_trees;
    bool whole_program;
    FnState *fs;
    int global_count;
    PlumTy *result;       /* the current function's result type, for return */
    const char *path;     /* the module being compiled; NULL for the program's own file */
    uint32_t inline_line; /* while inlining a call: its line, which the code gets */
    /* Coverage (PlumCompileModule.cover): the probes so far, the number of
     * the module being compiled if it has them (-1 if not), and whether
     * any module has them (then no call is inlined). */
    PLUM_ARRAY(PlumCoverProbe) probes;
    int cover_module;
    bool covering;
} Compiler;

static void compile_expr(Compiler *c, const PlumExpr *e);
static bool compile_text_chain(Compiler *c, const PlumExpr *e);
static void compile_stmt(Compiler *c, const PlumStmt *s);
static uint16_t method_id(Compiler *c, const char *name);
static const PlumBranch *method_decl(const PlumSymbol *decl, const char *name, int depth);
static bool compile_native_value(Compiler *c, const PlumExpr *e);
static const PlumTy *operator_param(const PlumTy *t, const char *name, const PlumTy *arg);
static bool items_have_equals(const PlumTy *list);
static bool read_as_list(const PlumTy *t);
static void emit_as_list(Compiler *c, const PlumTy *t, uint32_t line);
static bool elems_have_equals(const PlumTy *elem);
static void compile_method_body(Compiler *c, PlumFunction *fn, const PlumBranch *m);
static const PlumCase *named_case(const PlumExpr *callee, PlumSymbol **kind);
static void compile_case_value(Compiler *c, const PlumExpr *e, const PlumExpr *callee,
                               PlumSymbol *kind, const PlumCase *cs);

/* ------------------------------------------------------------------ */
/* Emitting                                                            */
/* ------------------------------------------------------------------ */

static PlumChunk *chunk(Compiler *c) {
    return c->fs->fn->chunk;
}

static void op(Compiler *c, PlumOpcode o, uint32_t line) {
    if (c->inline_line != 0) {
        line = c->inline_line; /* an inlined function's code is on the call's line */
    }
    c->fs->last_op = chunk(c)->code.len;
    plum_chunk_write_op(chunk(c), o, line);
}

static void op1(Compiler *c, PlumOpcode o, uint16_t a, uint32_t line) {
    op(c, o, line);
    plum_chunk_write_u16(chunk(c), a, line);
}

static void op2(Compiler *c, PlumOpcode o, uint16_t a, uint16_t b, uint32_t line) {
    op1(c, o, a, line);
    plum_chunk_write_u16(chunk(c), b, line);
}

/* A coverage probe for a statement on `line`, if this module counts its
 * lines: COVER n, with n's high and low 16 bits as its operands. */
static void cover(Compiler *c, uint32_t line) {
    if (c->cover_module < 0 || c->inline_line != 0 || c->probes.len >= UINT32_MAX) {
        return;
    }
    uint32_t id = (uint32_t)c->probes.len;
    PlumCoverProbe probe = {(uint32_t)c->cover_module, line};
    plum_array_push(&c->probes, probe);
    op2(c, PLUM_OP_COVER, (uint16_t)(id >> 16), (uint16_t)(id & 0xFFFF), line);
}

static void unsupported(Compiler *c, PlumSpan span, const char *what, int issue) {
    plum_diag_error(c->diags, span, "E0601",
                    "%s: not supported by the compiler yet (see the roadmap, #%d)", what, issue);
}

static uint16_t constant(Compiler *c, PlumValue v, PlumSpan span) {
    if (plum_is_obj(v, PLUM_OBJ_STRING)) {
        plum_as_obj(v)->flags |= PLUM_OBJ_FROZEN; /* never appended to in place */
    }
    size_t i = plum_chunk_add_constant(chunk(c), v);
    if (i >= NO_FORMAT) {
        plum_diag_error(c->diags, span, "E0602",
                        "this function has more than 65535 constants; split it into smaller ones");
        return 0;
    }
    return (uint16_t)i;
}

static void emit_const(Compiler *c, PlumValue v, PlumSpan span) {
    op1(c, PLUM_OP_CONST, constant(c, v, span), span.line);
}

/* Emit a forward jump; returns where its operand is, for patching. */
static size_t emit_jump(Compiler *c, PlumOpcode o, uint32_t line) {
    op1(c, o, 0xFFFF, line);
    return chunk(c)->code.len - 2;
}

/* Point the jump whose operand is at `at` to the current position. */
static void patch_jump(Compiler *c, size_t at, PlumSpan span) {
    size_t distance = chunk(c)->code.len - (at + 2);
    if (distance > 0xFFFF) {
        plum_diag_error(c->diags, span, "E0602",
                        "this block is too long to jump over; split it into functions");
        return;
    }
    chunk(c)->code.items[at] = (uint8_t)(distance & 0xFF);
    chunk(c)->code.items[at + 1] = (uint8_t)(distance >> 8);
}

static void emit_loop(Compiler *c, size_t start, PlumSpan span) {
    size_t distance = chunk(c)->code.len + 3 - start;
    if (distance > 0xFFFF) {
        plum_diag_error(c->diags, span, "E0602", "this loop is too long; split it into functions");
        distance = 0;
    }
    op1(c, PLUM_OP_LOOP, (uint16_t)distance, span.line);
}

/* ------------------------------------------------------------------ */
/* Slots                                                               */
/* ------------------------------------------------------------------ */

/*
 * Can no program see when a value of type `t` is freed? True for numbers,
 * strings and collections of them. Not for objects, whose weak references
 * read none once they go, nor for files, sockets, functions (which may
 * hold objects) or tasks: moving such a value on its last use (moves.c)
 * could free it before the variable goes out of scope. Nor for a heap,
 * whatever its items: one ordered by a key holds the key function, and
 * the type doesn't say which heaps have one.
 */
static bool freed_unseen(const PlumTy *t) {
    if (t == NULL) {
        return false;
    }
    switch (t->kind) {
    case PLUM_TY_NONE:
    case PLUM_TY_BOOL:
    case PLUM_TY_INT:
    case PLUM_TY_FLOAT:
    case PLUM_TY_STR:
    case PLUM_TY_BYTE:
    case PLUM_TY_JSON:
        return true;
    case PLUM_TY_LIST:
    case PLUM_TY_SET:
    case PLUM_TY_OPTIONAL:
    case PLUM_TY_DEQUE:
    case PLUM_TY_COUNTER:
        return freed_unseen(t->as.elem);
    case PLUM_TY_MAP:
        return freed_unseen(t->as.map.key) && freed_unseen(t->as.map.value);
    case PLUM_TY_TUPLE:
        for (size_t i = 0; i < t->as.tuple.count; i++) {
            if (!freed_unseen(t->as.tuple.items[i])) {
                return false;
            }
        }
        return true;
    default:
        return false;
    }
}

/* Move a local on its last use where its slot only ever holds values
 * whose freeing can't be seen (moves.c), then forget the slots. */
static void finish_moves(FnState *fs) {
    plum_chunk_moves(fs->fn->chunk, fs->fn->slot_count, fs->movable.items, fs->movable.len);
    plum_array_free(&fs->movable);
}

/* What a slot holds, for finish_moves: a number or bool (no reference to
 * move, and no change to the slot's state), a value whose freeing no one
 * can see (moved on its last read), or anything else (never moved). */
enum { SLOT_NUMBER, SLOT_MOVABLE, SLOT_OTHER };

static int slot_holds(const PlumTy *t) {
    if (t != NULL && (t->kind == PLUM_TY_INT || t->kind == PLUM_TY_FLOAT ||
                      t->kind == PLUM_TY_BOOL || t->kind == PLUM_TY_BYTE)) {
        return SLOT_NUMBER;
    }
    return freed_unseen(t) ? SLOT_MOVABLE : SLOT_OTHER;
}

/* Record what a slot holds, for finish_moves. */
static void mark_slot(FnState *fs, int slot, int holds) {
    while (fs->movable.len <= (size_t)slot) {
        plum_array_push(&fs->movable, 0);
    }
    if (holds == SLOT_OTHER) {
        fs->movable.items[slot] = 2;
    } else if (holds == SLOT_MOVABLE && fs->movable.items[slot] == 0) {
        fs->movable.items[slot] = 1;
    }
}

/* A slot for `sym` (NULL: a hidden one), which holds `holds` (SLOT_...). */
static uint16_t new_slot(Compiler *c, PlumSymbol *sym, PlumSpan span, int holds) {
    FnState *fs = c->fs;
    if (fs->next_slot >= MAX_SLOTS) {
        plum_diag_error(c->diags, span, "E0602",
                        "this function has more than 65535 local variables");
        return 0;
    }
    int slot = fs->next_slot++;
    if (fs->next_slot > fs->fn->slot_count) {
        fs->fn->slot_count = fs->next_slot;
    }
    mark_slot(fs, slot, holds);
    if (sym != NULL) {
        sym->slot = slot;
        sym->has_slot = true;
    }
    return (uint16_t)slot;
}

static uint16_t new_local(Compiler *c, PlumSymbol *sym, PlumSpan span) {
    return new_slot(c, sym, span, sym != NULL ? slot_holds(sym->ty) : SLOT_OTHER);
}

/*
 * The index of `sym` among `fs`'s captures, adding it if needed: from the
 * enclosing function's cell when declared there, otherwise from what the
 * enclosing function itself captured.
 */
static int capture_index(FnState *fs, PlumSymbol *sym) {
    for (size_t i = 0; i < fs->captures.len; i++) {
        if (fs->captures.items[i].sym == sym) {
            return (int)i;
        }
    }
    FnState *outer = fs->enclosing;
    Capture cap = {sym, {true, 0}};
    if (outer->depth == sym->function_depth) {
        cap.from.index = (uint16_t)sym->slot;
    } else {
        cap.from.from_local = false;
        cap.from.index = (uint16_t)capture_index(outer, sym);
    }
    plum_array_push(&fs->captures, cap);
    return (int)fs->captures.len - 1;
}

/* Where a symbol lives right now: 0 a local slot, 1 a global, 2 a capture. */
static int symbol_place(Compiler *c, PlumSymbol *sym, uint16_t *index) {
    if (sym->global) {
        *index = (uint16_t)sym->slot;
        return 1;
    }
    if (sym->function_depth != c->fs->depth) {
        *index = (uint16_t)capture_index(c->fs, sym);
        return 2;
    }
    *index = (uint16_t)sym->slot;
    return 0;
}

static void load_symbol(Compiler *c, PlumSymbol *sym, PlumSpan span) {
    if (!sym->has_slot) {
        unsupported(c, span, "this kind of name", 36);
        return;
    }
    if (sym == c->fs->self) {
        /* Calling itself through a capture would make a cycle the closure and its
         * cell can't escape; the running function is on the stack. */
        op(c, PLUM_OP_GET_SELF, span.line);
        return;
    }
    uint16_t n;
    switch (symbol_place(c, sym, &n)) {
    case 1:
        op1(c, PLUM_OP_GET_GLOBAL, n, span.line);
        return;
    case 2:
        op1(c, PLUM_OP_GET_CAPTURE, n, span.line);
        return;
    default:
        op1(c, sym->captured ? PLUM_OP_GET_CELL : PLUM_OP_GET_LOCAL, n, span.line);
        return;
    }
}

static void store_symbol(Compiler *c, PlumSymbol *sym, PlumSpan span) {
    uint16_t n;
    switch (symbol_place(c, sym, &n)) {
    case 1:
        op1(c, PLUM_OP_SET_GLOBAL, n, span.line);
        return;
    case 2:
        op1(c, PLUM_OP_SET_CAPTURE, n, span.line);
        return;
    default:
        op1(c, sym->captured ? PLUM_OP_SET_CELL : PLUM_OP_SET_LOCAL, n, span.line);
        return;
    }
}

/* A new local of a captured variable goes in a cell, so closures share it. */
static void box_if_captured(Compiler *c, const PlumSymbol *sym, PlumSpan span) {
    if (sym != NULL && sym->captured && !sym->global) {
        op1(c, PLUM_OP_BOX_LOCAL, (uint16_t)sym->slot, span.line);
    }
}

/* An in-place instruction (method, index or path) on a variable: the local,
 * global or capture form, and its operand. */
static PlumOpcode place_op(Compiler *c, PlumSymbol *sym, PlumOpcode local, PlumOpcode global,
                           PlumOpcode capture, uint16_t *operand) {
    int kind = symbol_place(c, sym, operand);
    return kind == 0 ? local : kind == 1 ? global : capture;
}

/* ------------------------------------------------------------------ */
/* Types and conversions                                               */
/* ------------------------------------------------------------------ */

static bool ty_is(const PlumTy *t, PlumTyKind kind) {
    return t != NULL && t->kind == kind;
}

static bool int_like(const PlumTy *t) {
    return ty_is(t, PLUM_TY_INT) || ty_is(t, PLUM_TY_BYTE);
}

/*
 * Typed instructions (ADD_INT, LT_FLOAT, ...) trust their operands' types:
 * that is what lets them skip the checks. The checker gives every value a
 * type; one it left open would reach such an instruction as whatever it
 * happens to be (#326). Rather than guess, stop: true (with E0603) when `t`
 * isn't known. A never value (throw) is fine: it doesn't arrive.
 */
static bool untyped(Compiler *c, const PlumTy *t, PlumSpan span) {
    if (t != NULL && t->kind != PLUM_TY_ERROR && t->kind != PLUM_TY_UNKNOWN) {
        return false;
    }
    plum_diag_error(c->diags, span, "E0603",
                    "the type of this value isn't known here, so it can't be compiled; this is "
                    "a bug in Plumlang, please report it with the program");
    return true;
}

/* The checker allowed `from` where `to` is expected; convert if needed. */
static bool widens(const PlumTy *from, const PlumTy *to) {
    if (to != NULL && to->kind == PLUM_TY_OPTIONAL) {
        to = to->as.elem;
    }
    return int_like(from) && ty_is(to, PLUM_TY_FLOAT);
}

/*
 * How many levels of lists, map values and tuples down a value of type `t`
 * may hold a none: 0 for a T? or none itself, -1 when it can't hold one.
 * A Json (whose nulls are already JSON nulls) and a tree object (written
 * as its fields) aren't looked into.
 */
static int none_depth(const PlumTy *t) {
    if (t == NULL) {
        return -1;
    }
    int inner = -1;
    switch (t->kind) {
    case PLUM_TY_NONE:
        return 0;
    case PLUM_TY_OPTIONAL:
        inner = none_depth(t->as.elem);
        return inner > 0 ? inner : 0;
    case PLUM_TY_LIST:
        inner = none_depth(t->as.elem);
        break;
    case PLUM_TY_MAP:
        inner = none_depth(t->as.map.value);
        break;
    case PLUM_TY_TUPLE:
        for (size_t i = 0; i < t->as.tuple.count; i++) {
            int d = none_depth(t->as.tuple.items[i]);
            inner = d > inner ? d : inner;
        }
        break;
    default:
        return -1;
    }
    return inner < 0 ? -1 : inner + 1;
}

/*
 * A value of type `from` becomes a Json (or Json?): a none in it becomes a
 * JSON null (#271), except a none that is the whole of a Json? (absent).
 */
static void emit_to_json(Compiler *c, const PlumTy *from, bool optional, uint32_t line) {
    if (ty_is(from, PLUM_TY_JSON) || plum_ty_is_loose(from)) {
        return;
    }
    int depth = none_depth(from);
    if (depth < 0 || (optional && depth == 0) || depth > 0x7FFF) {
        return;
    }
    op1(c, PLUM_OP_TO_JSON, (uint16_t)((unsigned)depth << 1 | (optional ? 1u : 0u)), line);
}

static void to_json(Compiler *c, const PlumTy *from, const PlumTy *to, uint32_t line) {
    bool optional = ty_is(to, PLUM_TY_OPTIONAL);
    if (ty_is(optional ? to->as.elem : to, PLUM_TY_JSON)) {
        emit_to_json(c, from, optional, line);
    }
}

static void widen(Compiler *c, const PlumTy *from, const PlumTy *to, uint32_t line) {
    if (widens(from, to)) {
        op(c, PLUM_OP_INT_TO_FLOAT, line);
    }
    to_json(c, from, to, line);
}

static void compile_tuple(Compiler *c, const PlumExpr *e, const PlumTy *to);

/* Compile `e` as a value of type `to`. */
static void compile_as(Compiler *c, const PlumExpr *e, const PlumTy *to) {
    if (e->kind == PLUM_EXPR_TUPLE) {
        compile_tuple(c, e, to);             /* (1, 2) as a (float, int): item by item */
        to_json(c, e->ty, to, e->span.line); /* (none, 1) as a Json: (null, 1) */
        return;
    }
    compile_expr(c, e);
    widen(c, e->ty, to, e->span.line);
}

/* ------------------------------------------------------------------ */
/* Expressions                                                         */
/* ------------------------------------------------------------------ */

static PlumOpcode arith_op(PlumTokenKind tok, bool fl) {
    switch (tok) {
    case PLUM_TOK_PLUS:
        return fl ? PLUM_OP_ADD_FLOAT : PLUM_OP_ADD_INT;
    case PLUM_TOK_MINUS:
        return fl ? PLUM_OP_SUB_FLOAT : PLUM_OP_SUB_INT;
    case PLUM_TOK_STAR:
        return fl ? PLUM_OP_MUL_FLOAT : PLUM_OP_MUL_INT;
    case PLUM_TOK_SLASH:
        return PLUM_OP_DIV_FLOAT;
    case PLUM_TOK_SLASH_SLASH:
        return fl ? PLUM_OP_FLOORDIV_FLOAT : PLUM_OP_FLOORDIV_INT;
    case PLUM_TOK_PERCENT:
        return fl ? PLUM_OP_MOD_FLOAT : PLUM_OP_MOD_INT;
    case PLUM_TOK_STAR_STAR:
        return fl ? PLUM_OP_POW_FLOAT : PLUM_OP_POW_INT;
    case PLUM_TOK_AMP:
        return PLUM_OP_BAND;
    case PLUM_TOK_PIPE:
        return PLUM_OP_BOR;
    case PLUM_TOK_CARET:
        return PLUM_OP_BXOR;
    case PLUM_TOK_LESS_LESS:
        return PLUM_OP_SHL;
    default:
        return PLUM_OP_SHR;
    }
}

static PlumOpcode compare_op(PlumTokenKind tok, int kind /* 0 int, 1 float, 2 str */) {
    static const PlumOpcode table[4][3] = {
        {PLUM_OP_LT_INT, PLUM_OP_LT_FLOAT, PLUM_OP_LT_STR},
        {PLUM_OP_LE_INT, PLUM_OP_LE_FLOAT, PLUM_OP_LE_STR},
        {PLUM_OP_GT_INT, PLUM_OP_GT_FLOAT, PLUM_OP_GT_STR},
        {PLUM_OP_GE_INT, PLUM_OP_GE_FLOAT, PLUM_OP_GE_STR},
    };
    int row = tok == PLUM_TOK_LESS      ? 0
              : tok == PLUM_TOK_LESS_EQ ? 1
              : tok == PLUM_TOK_GREATER ? 2
                                        : 3;
    return table[row][kind];
}

/*
 * A variable the VM can read straight from the running function's slots:
 * a local of this function that no closure captured (so it isn't in a
 * cell). The _L instructions take it as their right operand.
 */
static bool plain_local(Compiler *c, const PlumExpr *e, uint16_t *slot) {
    if (e->kind != PLUM_EXPR_NAME || plum_expr_native_constant(e) != NULL) {
        return false;
    }
    const PlumSymbol *sym = e->symbol;
    if (sym == NULL || sym->kind == PLUM_SYM_NATIVE || !sym->has_slot || sym->global ||
        sym->captured || sym == c->fs->self || sym->function_depth != c->fs->depth) {
        return false;
    }
    *slot = (uint16_t)sym->slot;
    return true;
}

/*
 * The right operand of an int or float operation as an operand of the
 * instruction itself (ADD_INT_K, MUL_FLOAT_L, ...) when it is a literal or
 * a plain local: one instruction instead of two. Emits it and returns
 * true, or emits nothing and returns false. The checker has proven both
 * operands' types; the left one is already on the stack, as a float if
 * `fl`.
 */
static bool fused_right(Compiler *c, PlumTokenKind tok, bool fl, const PlumTy *lty,
                        const PlumExpr *right, uint32_t line) {
    /* rows: + - * / // %; columns: int constant, int local, float constant, float local */
    static const PlumOpcode table[6][4] = {
        {PLUM_OP_ADD_INT_K, PLUM_OP_ADD_INT_L, PLUM_OP_ADD_FLOAT_K, PLUM_OP_ADD_FLOAT_L},
        {PLUM_OP_SUB_INT_K, PLUM_OP_SUB_INT_L, PLUM_OP_SUB_FLOAT_K, PLUM_OP_SUB_FLOAT_L},
        {PLUM_OP_MUL_INT_K, PLUM_OP_MUL_INT_L, PLUM_OP_MUL_FLOAT_K, PLUM_OP_MUL_FLOAT_L},
        {PLUM_OPCODE_COUNT, PLUM_OPCODE_COUNT, PLUM_OP_DIV_FLOAT_K, PLUM_OP_DIV_FLOAT_L},
        {PLUM_OP_FLOORDIV_INT_K, PLUM_OPCODE_COUNT, PLUM_OPCODE_COUNT, PLUM_OPCODE_COUNT},
        {PLUM_OP_MOD_INT_K, PLUM_OPCODE_COUNT, PLUM_OPCODE_COUNT, PLUM_OPCODE_COUNT},
    };
    int row = tok == PLUM_TOK_PLUS          ? 0
              : tok == PLUM_TOK_MINUS       ? 1
              : tok == PLUM_TOK_STAR        ? 2
              : tok == PLUM_TOK_SLASH       ? 3
              : tok == PLUM_TOK_SLASH_SLASH ? 4
              : tok == PLUM_TOK_PERCENT     ? 5
                                            : -1;
    if (row < 0 || (!fl && !(int_like(lty) && int_like(right->ty))) ||
        (fl && !int_like(lty) && !ty_is(lty, PLUM_TY_FLOAT))) {
        return false;
    }
    uint16_t slot;
    PlumOpcode o = PLUM_OPCODE_COUNT;
    uint16_t operand = 0;
    if (!fl && right->kind == PLUM_EXPR_INT) {
        /* // and % by a constant above 0 can't fail: no zero or overflow check */
        if (row < 4 || right->as.i > 0) {
            o = table[row][0];
            operand = constant(c, plum_int(right->as.i), right->span);
        }
    } else if (!fl && plain_local(c, right, &slot)) {
        o = table[row][1];
        operand = slot;
    } else if (fl && (right->kind == PLUM_EXPR_FLOAT || right->kind == PLUM_EXPR_INT)) {
        /* an int literal is converted here, as INT_TO_FLOAT would at run time */
        double v = right->kind == PLUM_EXPR_FLOAT ? right->as.f : (double)right->as.i;
        o = table[row][2];
        if (o != PLUM_OPCODE_COUNT) {
            operand = constant(c, plum_float(v), right->span);
        }
    } else if (fl && ty_is(right->ty, PLUM_TY_FLOAT) && plain_local(c, right, &slot)) {
        o = table[row][3];
        operand = slot;
    }
    if (o == PLUM_OPCODE_COUNT) {
        return false;
    }
    op1(c, o, operand, line);
    return true;
}

/*
 * int local op int literal from -32768 to 32767, pushed by one
 * instruction (MOD_INT_LK, ...).
 * Emits it and returns true, or emits nothing and returns false.
 */
static bool fused_both(Compiler *c, PlumTokenKind tok, const PlumExpr *left, const PlumExpr *right,
                       uint32_t line) {
    static const struct {
        PlumTokenKind tok;
        PlumOpcode o;
    } ops[] = {
        {PLUM_TOK_PLUS, PLUM_OP_ADD_INT_LK},    {PLUM_TOK_MINUS, PLUM_OP_SUB_INT_LK},
        {PLUM_TOK_STAR, PLUM_OP_MUL_INT_LK},    {PLUM_TOK_SLASH_SLASH, PLUM_OP_FLOORDIV_INT_LK},
        {PLUM_TOK_PERCENT, PLUM_OP_MOD_INT_LK},
    };
    uint16_t slot;
    if (right->kind != PLUM_EXPR_INT || right->as.i < INT16_MIN || right->as.i > INT16_MAX ||
        !int_like(left->ty) || !int_like(right->ty) || !plain_local(c, left, &slot)) {
        return false;
    }
    for (size_t i = 0; i < sizeof ops / sizeof ops[0]; i++) {
        if (ops[i].tok == tok && (i < 3 || right->as.i > 0)) { /* // and %: above 0 */
            /* the literal is the instruction's operand: no constant to load */
            op2(c, ops[i].o, slot, (uint16_t)(int16_t)right->as.i, line);
            return true;
        }
    }
    return false;
}

/*
 * local op local, both ints or both floats, for + - *: pushed by one
 * instruction (ADD_INT_LL, MUL_FLOAT_LL, ...) instead of GET_LOCAL and an
 * _L form (#123). Emits it and returns true, or emits nothing and returns
 * false.
 */
static bool fused_locals(Compiler *c, PlumTokenKind tok, bool fl, const PlumExpr *left,
                         const PlumExpr *right, uint32_t line) {
    static const PlumOpcode ops[3][2] = {
        {PLUM_OP_ADD_INT_LL, PLUM_OP_ADD_FLOAT_LL},
        {PLUM_OP_SUB_INT_LL, PLUM_OP_SUB_FLOAT_LL},
        {PLUM_OP_MUL_INT_LL, PLUM_OP_MUL_FLOAT_LL},
    };
    int row = tok == PLUM_TOK_PLUS ? 0 : tok == PLUM_TOK_MINUS ? 1 : tok == PLUM_TOK_STAR ? 2 : -1;
    uint16_t a, b;
    if (row < 0 ||
        (fl ? !ty_is(left->ty, PLUM_TY_FLOAT) || !ty_is(right->ty, PLUM_TY_FLOAT)
            : !int_like(left->ty) || !int_like(right->ty)) ||
        !plain_local(c, left, &a) || !plain_local(c, right, &b)) {
        return false;
    }
    op2(c, ops[row][fl], a, b, line);
    return true;
}

/*
 * The method (from_int or from_float) that makes an object of type `obj`
 * of a number of type `num` beside it in an operator (spec 8.5), or NULL
 * if obj isn't an object with one.
 */
static const PlumBranch *conversion(const PlumTy *obj, const PlumTy *num) {
    const char *name = plum_conversion_method(num);
    if (name == NULL || (!ty_is(obj, PLUM_TY_TREE) && !ty_is(obj, PLUM_TY_TRAIT))) {
        return NULL;
    }
    const PlumBranch *m = method_decl(obj->as.decl, name, 0);
    return m != NULL && m->ty != NULL && m->ty->as.func.param_count == 1 ? m : NULL;
}

/*
 * left op right between an object and a number that the object's method
 * `name` doesn't take itself, which the checker allowed because the
 * object's tree has from_int or from_float (spec 8.5). Object on the left:
 * obj.name(obj.from_int(n)). Number on the left: obj.from_int(n).name(obj),
 * with n computed first. `left` is NULL when its value is already pushed.
 * Emits nothing and returns false if this isn't such a case.
 */
static bool mixed_operator(Compiler *c, const char *name, const PlumExpr *left, const PlumTy *lty,
                           const PlumExpr *right, uint32_t line) {
    const PlumBranch *conv = conversion(lty, right->ty);
    if (conv != NULL) {
        if (left != NULL) {
            compile_expr(c, left);
        }
        op(c, PLUM_OP_DUP, line);
        compile_as(c, right, conv->ty->as.func.params[0].ty);
        op2(c, PLUM_OP_INVOKE, method_id(c, conv->name), 1, line);
        op2(c, PLUM_OP_INVOKE, method_id(c, name), 1, line);
        return true;
    }
    conv = conversion(right->ty, lty);
    if (conv == NULL) {
        return false;
    }
    /* Two hidden locals keep the order left to right: n, the number, and
     * o, the object. o's last read moves the object out, so the hidden
     * slot doesn't keep it alive after the operator, as with obj + n
     * (spec 11.2). Neither slot is marked SLOT_OTHER, which would stop
     * moves for a variable that reuses it later. */
    int saved = c->fs->next_slot;
    uint16_t n = new_slot(c, NULL, left != NULL ? left->span : right->span, SLOT_NUMBER);
    uint16_t o = new_slot(c, NULL, right->span, SLOT_MOVABLE);
    if (left != NULL) {
        compile_expr(c, left);
    }
    op1(c, PLUM_OP_SET_LOCAL, n, line);
    compile_expr(c, right);
    op1(c, PLUM_OP_SET_LOCAL, o, line);
    op1(c, PLUM_OP_GET_LOCAL, o, line);
    op1(c, PLUM_OP_GET_LOCAL, n, line);
    widen(c, lty, conv->ty->as.func.params[0].ty, line);
    op2(c, PLUM_OP_INVOKE, method_id(c, conv->name), 1, line);
    op1(c, PLUM_OP_MOVE_LOCAL, o, line);
    op2(c, PLUM_OP_INVOKE, method_id(c, name), 1, line);
    c->fs->next_slot = saved;
    return true;
}

/*
 * left op right for arithmetic and bitwise operators (also compound
 * assignment): both operands are converted to the result's type as they
 * are computed. `left` is NULL when the left value is already pushed.
 */
static void arithmetic(Compiler *c, PlumTokenKind tok, const PlumExpr *left, const PlumTy *lty,
                       const PlumExpr *right, uint32_t line) {
    if (untyped(c, lty, left != NULL ? left->span : right->span) ||
        untyped(c, right->ty, right->span)) {
        return;
    }
    const char *name = plum_operator_method(tok);
    const PlumTy *param = name != NULL ? operator_param(lty, name, right->ty) : NULL;
    if (param != NULL) {
        /* v + w on objects is v.plus(w), found in v's own tree's table */
        if (left != NULL) {
            compile_expr(c, left);
        }
        compile_as(c, right, param);
        op2(c, PLUM_OP_INVOKE, method_id(c, name), 1, line);
        return;
    }
    if (name != NULL && mixed_operator(c, name, left, lty, right, line)) {
        return; /* big + 1, 1 + big */
    }
    bool fl = tok == PLUM_TOK_SLASH || ty_is(lty, PLUM_TY_FLOAT) || ty_is(right->ty, PLUM_TY_FLOAT);
    if (left != NULL && !fl && fused_both(c, tok, left, right, line)) {
        return;
    }
    if (left != NULL && fused_locals(c, tok, fl, left, right, line)) {
        return;
    }
    if (left != NULL) {
        compile_expr(c, left);
    }
    if (fl && int_like(lty)) {
        op(c, PLUM_OP_INT_TO_FLOAT, line);
    }
    if (fused_right(c, tok, fl, lty, right, line)) {
        return;
    }
    compile_expr(c, right);
    if (fl && int_like(right->ty)) {
        op(c, PLUM_OP_INT_TO_FLOAT, line);
    }
    if (tok == PLUM_TOK_PLUS && ty_is(lty, PLUM_TY_STR)) {
        op(c, PLUM_OP_CONCAT, line);
        return;
    }
    if (tok == PLUM_TOK_PLUS && ty_is(lty, PLUM_TY_LIST)) {
        op(c, PLUM_OP_CONCAT_LIST, line);
        return;
    }
    op(c, arith_op(tok, fl), line);
}

/*
 * Is `e` a comparison of two numbers (== != < <= > >=) that a typed
 * instruction does? 0: as ints, 1: as floats (either operand a float),
 * -1: no (strings, objects with compare or equals, anything else).
 */
static int number_comparison(const PlumExpr *e) {
    if (e->kind != PLUM_EXPR_BINARY) {
        return -1;
    }
    PlumTokenKind tok = e->as.binary.op;
    const PlumExpr *l = e->as.binary.left, *r = e->as.binary.right;
    bool ints = int_like(l->ty) && int_like(r->ty);
    bool floats = !ints && (int_like(l->ty) || ty_is(l->ty, PLUM_TY_FLOAT)) &&
                  (int_like(r->ty) || ty_is(r->ty, PLUM_TY_FLOAT));
    switch (tok) {
    case PLUM_TOK_EQ_EQ:
    case PLUM_TOK_BANG_EQ:
    case PLUM_TOK_LESS:
    case PLUM_TOK_LESS_EQ:
    case PLUM_TOK_GREATER:
    case PLUM_TOK_GREATER_EQ:
        /* numbers have no compare or equals method to call instead */
        return ints ? 0 : floats ? 1 : -1;
    default:
        return -1;
    }
}

/* Push both operands of a comparison, as floats when `floats`. */
static void compile_compared(Compiler *c, const PlumExpr *l, const PlumExpr *r, bool floats,
                             uint32_t line) {
    compile_expr(c, l);
    if (floats && int_like(l->ty)) {
        op(c, PLUM_OP_INT_TO_FLOAT, line);
    }
    compile_expr(c, r);
    if (floats && int_like(r->ty)) {
        op(c, PLUM_OP_INT_TO_FLOAT, line);
    }
}

typedef PLUM_ARRAY(size_t) Jumps;

/*
 * Compile `e` as the condition of an if or a while: add to `out` the
 * jumps (to patch) taken when it is false. A comparison of two numbers
 * compares and jumps in one instruction; `a and b` jumps out at the first
 * false operand, with no bool left to pop. Anything else is computed and
 * tested with JUMP_IF_FALSE.
 */
static void compile_cond(Compiler *c, const PlumExpr *e, Jumps *out) {
    uint32_t line = e->span.line;
    if (e->kind == PLUM_EXPR_BINARY && e->as.binary.op == PLUM_TOK_AND) {
        compile_cond(c, e->as.binary.left, out);
        compile_cond(c, e->as.binary.right, out);
        return;
    }
    int kind = number_comparison(e);
    if (kind < 0) {
        compile_expr(c, e);
        plum_array_push(out, emit_jump(c, PLUM_OP_JUMP_IF_FALSE, line));
        return;
    }
    static const PlumOpcode jumps[6][2] = {
        {PLUM_OP_JUMP_IF_NOT_EQ_INT, PLUM_OP_JUMP_IF_NOT_EQ_FLOAT},
        {PLUM_OP_JUMP_IF_NOT_NE_INT, PLUM_OP_JUMP_IF_NOT_NE_FLOAT},
        {PLUM_OP_JUMP_IF_NOT_LT_INT, PLUM_OP_JUMP_IF_NOT_LT_FLOAT},
        {PLUM_OP_JUMP_IF_NOT_LE_INT, PLUM_OP_JUMP_IF_NOT_LE_FLOAT},
        {PLUM_OP_JUMP_IF_NOT_GT_INT, PLUM_OP_JUMP_IF_NOT_GT_FLOAT},
        {PLUM_OP_JUMP_IF_NOT_GE_INT, PLUM_OP_JUMP_IF_NOT_GE_FLOAT},
    };
    PlumTokenKind tok = e->as.binary.op;
    int row = tok == PLUM_TOK_EQ_EQ     ? 0
              : tok == PLUM_TOK_BANG_EQ ? 1
              : tok == PLUM_TOK_LESS    ? 2
              : tok == PLUM_TOK_LESS_EQ ? 3
              : tok == PLUM_TOK_GREATER ? 4
                                        : 5;
    const PlumExpr *l = e->as.binary.left, *r = e->as.binary.right;
    uint16_t mod_slot;
    if (kind == 0 && row < 2 && r->kind == PLUM_EXPR_INT && r->as.i == 0 &&
        l->kind == PLUM_EXPR_BINARY && l->as.binary.op == PLUM_TOK_PERCENT && int_like(l->ty) &&
        int_like(l->as.binary.left->ty) && l->as.binary.right->kind == PLUM_EXPR_INT &&
        l->as.binary.right->as.i > 0 && l->as.binary.right->as.i <= INT16_MAX &&
        plain_local(c, l->as.binary.left, &mod_slot)) {
        /* x % k == 0 (or != 0) for an int local and a literal above 0: one
         * instruction, which can't fail (#123) */
        op2(c, row == 0 ? PLUM_OP_JUMP_IF_NOT_MOD_EQ0_LK : PLUM_OP_JUMP_IF_NOT_MOD_NE0_LK, mod_slot,
            (uint16_t)l->as.binary.right->as.i, line);
        plum_chunk_write_u16(chunk(c), 0xFFFF, line);
        plum_array_push(out, chunk(c)->code.len - 2);
        return;
    }
    if (r->kind == PLUM_EXPR_INT || (kind == 1 && r->kind == PLUM_EXPR_FLOAT)) {
        /* Against a literal, which becomes an operand of the instruction; an
         * int literal against a float is converted here, as INT_TO_FLOAT would. */
        static const PlumOpcode jumps_k[6][2] = {
            {PLUM_OP_JUMP_IF_NOT_EQ_INT_K, PLUM_OP_JUMP_IF_NOT_EQ_FLOAT_K},
            {PLUM_OP_JUMP_IF_NOT_NE_INT_K, PLUM_OP_JUMP_IF_NOT_NE_FLOAT_K},
            {PLUM_OP_JUMP_IF_NOT_LT_INT_K, PLUM_OP_JUMP_IF_NOT_LT_FLOAT_K},
            {PLUM_OP_JUMP_IF_NOT_LE_INT_K, PLUM_OP_JUMP_IF_NOT_LE_FLOAT_K},
            {PLUM_OP_JUMP_IF_NOT_GT_INT_K, PLUM_OP_JUMP_IF_NOT_GT_FLOAT_K},
            {PLUM_OP_JUMP_IF_NOT_GE_INT_K, PLUM_OP_JUMP_IF_NOT_GE_FLOAT_K},
        };
        PlumValue k = kind == 0                    ? plum_int(r->as.i)
                      : r->kind == PLUM_EXPR_FLOAT ? plum_float(r->as.f)
                                                   : plum_float((double)r->as.i);
        uint16_t slot;
        if (kind == 0 && r->as.i >= INT16_MIN && r->as.i <= INT16_MAX && plain_local(c, l, &slot)) {
            /* an int local against a small literal: nothing pushed, nothing
             * loaded but the local */
            static const PlumOpcode jumps_lk[6] = {
                PLUM_OP_JUMP_IF_NOT_EQ_INT_LK, PLUM_OP_JUMP_IF_NOT_NE_INT_LK,
                PLUM_OP_JUMP_IF_NOT_LT_INT_LK, PLUM_OP_JUMP_IF_NOT_LE_INT_LK,
                PLUM_OP_JUMP_IF_NOT_GT_INT_LK, PLUM_OP_JUMP_IF_NOT_GE_INT_LK,
            };
            op2(c, jumps_lk[row], slot, (uint16_t)(int16_t)r->as.i, line);
            plum_chunk_write_u16(chunk(c), 0xFFFF, line);
            plum_array_push(out, chunk(c)->code.len - 2);
            return;
        }
        compile_expr(c, l);
        if (kind == 1 && int_like(l->ty)) {
            op(c, PLUM_OP_INT_TO_FLOAT, line);
        }
        op2(c, jumps_k[row][kind], constant(c, k, r->span), 0xFFFF, line);
        plum_array_push(out, chunk(c)->code.len - 2);
        return;
    }
    compile_compared(c, l, r, kind == 1, line);
    plum_array_push(out, emit_jump(c, jumps[row][kind], line));
}

static void patch_jumps(Compiler *c, Jumps *jumps, PlumSpan span) {
    for (size_t i = 0; i < jumps->len; i++) {
        patch_jump(c, jumps->items[i], span);
    }
    plum_array_free(jumps);
}

/*
 * a == b where a or b is an optional object of a tree with equals (T? and
 * T, or T? and T?): none equals only none, and two objects compare with
 * a.equals(b), as T == T does (#283). False if this isn't such a case.
 */
static bool optional_equals(Compiler *c, const PlumExpr *l, const PlumExpr *r, uint32_t line) {
    bool l_opt = ty_is(l->ty, PLUM_TY_OPTIONAL), r_opt = ty_is(r->ty, PLUM_TY_OPTIONAL);
    if (!l_opt && !r_opt) {
        return false;
    }
    const PlumTy *lt = l_opt ? l->ty->as.elem : l->ty;
    const PlumTy *rt = r_opt ? r->ty->as.elem : r->ty;
    if (lt == NULL || rt == NULL || rt->kind == PLUM_TY_NONE ||
        (lt->kind != PLUM_TY_TREE && lt->kind != PLUM_TY_TRAIT)) {
        return false;
    }
    const PlumBranch *equals = method_decl(lt->as.decl, "equals", 0);
    if (equals == NULL || equals->ty == NULL || equals->ty->as.func.param_count != 1 ||
        !plum_ty_assignable(rt, equals->ty->as.func.params[0].ty)) {
        return false;
    }
    int saved = c->fs->next_slot;
    uint16_t a = new_local(c, NULL, l->span);
    uint16_t b = new_local(c, NULL, r->span);
    compile_expr(c, l);
    op1(c, PLUM_OP_SET_LOCAL, a, line);
    compile_expr(c, r);
    op1(c, PLUM_OP_SET_LOCAL, b, line);
    /* a is none: the result is whether b is too */
    op1(c, PLUM_OP_GET_LOCAL, a, line);
    op(c, PLUM_OP_IS_NONE, line);
    size_t a_there = emit_jump(c, PLUM_OP_JUMP_IF_FALSE, line);
    op1(c, PLUM_OP_GET_LOCAL, b, line);
    op(c, PLUM_OP_IS_NONE, line);
    size_t done1 = emit_jump(c, PLUM_OP_JUMP, line);
    patch_jump(c, a_there, l->span);
    /* b is none and a isn't: bad */
    op1(c, PLUM_OP_GET_LOCAL, b, line);
    op(c, PLUM_OP_IS_NONE, line);
    size_t b_there = emit_jump(c, PLUM_OP_JUMP_IF_FALSE, line);
    op(c, PLUM_OP_FALSE, line);
    size_t done2 = emit_jump(c, PLUM_OP_JUMP, line);
    patch_jump(c, b_there, r->span);
    op1(c, PLUM_OP_GET_LOCAL, a, line);
    op1(c, PLUM_OP_GET_LOCAL, b, line);
    op2(c, PLUM_OP_INVOKE, method_id(c, "equals"), 1, line);
    patch_jump(c, done1, l->span);
    patch_jump(c, done2, r->span);
    c->fs->next_slot = saved;
    return true;
}

static void compile_binary(Compiler *c, const PlumExpr *e) {
    PlumTokenKind tok = e->as.binary.op;
    const PlumExpr *l = e->as.binary.left, *r = e->as.binary.right;
    uint32_t line = e->span.line;

    switch (tok) {
    case PLUM_TOK_AND:
    case PLUM_TOK_OR: {
        compile_expr(c, l);
        size_t skip = emit_jump(
            c, tok == PLUM_TOK_AND ? PLUM_OP_JUMP_IF_FALSE_KEEP : PLUM_OP_JUMP_IF_TRUE_KEEP, line);
        op(c, PLUM_OP_POP, line);
        compile_expr(c, r);
        patch_jump(c, skip, e->span);
        return;
    }
    case PLUM_TOK_QUESTION_QUESTION: {
        compile_expr(c, l);
        size_t skip = emit_jump(c, PLUM_OP_JUMP_IF_NOT_NONE_KEEP, line);
        op(c, PLUM_OP_POP, line);
        compile_as(c, r, e->ty);
        patch_jump(c, skip, e->span);
        return;
    }
    case PLUM_TOK_EQ_EQ:
    case PLUM_TOK_BANG_EQ: {
        /* Objects of a tree with equals (trait Equal) compare with it. */
        bool eq = tok == PLUM_TOK_EQ_EQ;
        PlumSymbol *decl =
            l->ty != NULL && (l->ty->kind == PLUM_TY_TREE || l->ty->kind == PLUM_TY_TRAIT)
                ? l->ty->as.decl
                : NULL;
        const PlumBranch *equals = decl != NULL ? method_decl(decl, "equals", 0) : NULL;
        if (equals != NULL && equals->ty != NULL && equals->ty->as.func.param_count == 1 &&
            plum_ty_assignable(r->ty, equals->ty->as.func.params[0].ty)) {
            compile_expr(c, l);
            compile_expr(c, r);
            op2(c, PLUM_OP_INVOKE, method_id(c, "equals"), 1, line);
            if (!eq) {
                op(c, PLUM_OP_NOT, line);
            }
            return;
        }
        if (mixed_operator(c, "equals", l, l->ty, r, line)) {
            if (!eq) { /* big == 1, 1 == big */
                op(c, PLUM_OP_NOT, line);
            }
            return;
        }
        if (optional_equals(c, l, r, line)) {
            if (!eq) {
                op(c, PLUM_OP_NOT, line);
            }
            return;
        }
        if (read_as_list(l->ty) && elems_have_equals(l->ty->as.elem)) {
            /* deques and heaps of objects with equals: their items, in
             * order, by it */
            compile_expr(c, l);
            emit_as_list(c, l->ty, line);
            compile_expr(c, r);
            emit_as_list(c, r->ty, line);
            op2(c, PLUM_OP_METHOD, PLUM_METHOD_LIST_EQUAL_ITEMS, 1, line);
            if (!eq) {
                op(c, PLUM_OP_NOT, line);
            }
            return;
        }
        if (ty_is(l->ty, PLUM_TY_LIST) && items_have_equals(l->ty)) {
            /* lists of objects with equals: item by item with it */
            compile_expr(c, l);
            compile_expr(c, r);
            op2(c, PLUM_OP_METHOD, PLUM_METHOD_LIST_EQUAL_ITEMS, 1, line);
            if (!eq) {
                op(c, PLUM_OP_NOT, line);
            }
            return;
        }
        /* Numbers compare with a typed instruction; anything else, generically. */
        int kind = number_comparison(e);
        bool ints = kind == 0, floats = kind == 1;
        compile_compared(c, l, r, floats, line);
        PlumOpcode o = ints     ? (eq ? PLUM_OP_EQ_INT : PLUM_OP_NE_INT)
                       : floats ? (eq ? PLUM_OP_EQ_FLOAT : PLUM_OP_NE_FLOAT)
                                : (eq ? PLUM_OP_EQ : PLUM_OP_NE);
        op(c, o, line);
        return;
    }
    case PLUM_TOK_LESS:
    case PLUM_TOK_LESS_EQ:
    case PLUM_TOK_GREATER:
    case PLUM_TOK_GREATER_EQ: {
        if (untyped(c, l->ty, l->span) || untyped(c, r->ty, r->span)) {
            return;
        }
        const PlumTy *param = operator_param(l->ty, "compare", r->ty);
        if (param != NULL) {
            /* a < b on objects is a.compare(b) < 0 */
            compile_expr(c, l);
            compile_as(c, r, param);
            op2(c, PLUM_OP_INVOKE, method_id(c, "compare"), 1, line);
            emit_const(c, plum_int(0), e->span);
            op(c, compare_op(tok, 0), line);
            return;
        }
        if (mixed_operator(c, "compare", l, l->ty, r, line)) {
            emit_const(c, plum_int(0), e->span); /* big < 1, 1 < big */
            op(c, compare_op(tok, 0), line);
            return;
        }
        if (ty_is(l->ty, PLUM_TY_TUPLE)) {
            /* tuples item by item */
            compile_expr(c, l);
            compile_expr(c, r);
            op1(c, PLUM_OP_ORDER_TUPLE,
                tok == PLUM_TOK_LESS      ? 0
                : tok == PLUM_TOK_LESS_EQ ? 1
                : tok == PLUM_TOK_GREATER ? 2
                                          : 3,
                line);
            return;
        }
        int kind = ty_is(l->ty, PLUM_TY_STR)                                    ? 2
                   : ty_is(l->ty, PLUM_TY_FLOAT) || ty_is(r->ty, PLUM_TY_FLOAT) ? 1
                                                                                : 0;
        compile_expr(c, l);
        if (kind == 1 && int_like(l->ty)) {
            op(c, PLUM_OP_INT_TO_FLOAT, line);
        }
        compile_expr(c, r);
        if (kind == 1 && int_like(r->ty)) {
            op(c, PLUM_OP_INT_TO_FLOAT, line);
        }
        op(c, compare_op(tok, kind), line);
        return;
    }
    case PLUM_TOK_IN:
        if (r->kind == PLUM_EXPR_RANGE) {
            /* x in a..b: a <= x and x < b (or <= b), with x computed once */
            int saved = c->fs->next_slot;
            uint16_t x = new_local(c, NULL, e->span);
            compile_expr(c, l);
            op1(c, PLUM_OP_SET_LOCAL, x, line);
            op1(c, PLUM_OP_GET_LOCAL, x, line);
            compile_expr(c, r->as.range.low);
            op(c, PLUM_OP_GE_INT, line);
            size_t skip = emit_jump(c, PLUM_OP_JUMP_IF_FALSE_KEEP, line);
            op(c, PLUM_OP_POP, line);
            op1(c, PLUM_OP_GET_LOCAL, x, line);
            compile_expr(c, r->as.range.high);
            op(c, r->as.range.inclusive ? PLUM_OP_LE_INT : PLUM_OP_LT_INT, line);
            patch_jump(c, skip, e->span);
            c->fs->next_slot = saved;
            return;
        }
        if (ty_is(r->ty, PLUM_TY_LIST) && items_have_equals(r->ty)) {
            /* x in xs: xs.contains(x) by equals, x computed first */
            int saved = c->fs->next_slot;
            uint16_t x = new_local(c, NULL, e->span);
            compile_as(c, l, r->ty->as.elem);
            op1(c, PLUM_OP_SET_LOCAL, x, line);
            compile_expr(c, r);
            op1(c, PLUM_OP_GET_LOCAL, x, line);
            op2(c, PLUM_OP_METHOD, PLUM_METHOD_LIST_CONTAINS_EQUALS, 1, line);
            c->fs->next_slot = saved;
            return;
        }
        if (read_as_list(r->ty) && elems_have_equals(r->ty->as.elem)) {
            /* x in a deque or heap of objects with equals: in its items,
             * as a list, by equals, x computed first */
            int saved = c->fs->next_slot;
            uint16_t x = new_local(c, NULL, e->span);
            compile_as(c, l, r->ty->as.elem);
            op1(c, PLUM_OP_SET_LOCAL, x, line);
            compile_expr(c, r);
            emit_as_list(c, r->ty, line);
            op1(c, PLUM_OP_GET_LOCAL, x, line);
            op2(c, PLUM_OP_METHOD, PLUM_METHOD_LIST_CONTAINS_EQUALS, 1, line);
            c->fs->next_slot = saved;
            return;
        }
        if (read_as_list(r->ty)) {
            /* x in a deque or heap: in its items, as a list */
            compile_as(c, l, r->ty->as.elem);
            compile_expr(c, r);
            emit_as_list(c, r->ty, line);
            op(c, PLUM_OP_CONTAINS, line);
            return;
        }
        compile_as(c, l, ty_is(r->ty, PLUM_TY_MAP) ? r->ty->as.map.key : r->ty->as.elem);
        compile_expr(c, r);
        op(c, PLUM_OP_CONTAINS, line);
        return;
    default:
        if (compile_text_chain(c, e)) {
            return;
        }
        arithmetic(c, tok, l, l->ty, r, line);
        return;
    }
}

/* Push the text of each part of an interpolated string. */
/*
 * Push the parts of an interpolated string, each as its text. With
 * `kinds`, an int or bool part with no format, and a str part with none,
 * is pushed as it is, and kinds[i] says which ('i', 'b', 's'): BUILD_TEXT
 * writes its text straight into the result, with no string made for it
 * (#122). Making the text of an int or bool can't fail or run any code, so
 * doing it at the end changes nothing a program can see.
 */
static void compile_interp_parts(Compiler *c, const PlumExpr *e, char *kinds) {
    for (size_t i = 0; i < e->as.interp.count; i++) {
        const PlumInterpPart *part = &e->as.interp.parts[i];
        if (kinds != NULL) {
            kinds[i] = 's';
        }
        if (part->expr == NULL) {
            emit_const(c, plum_obj(&plum_string_new(part->text, part->len)->obj), e->span);
            continue;
        }
        compile_expr(c, part->expr);
        const PlumTy *t = part->expr->ty;
        if (kinds != NULL && part->format == NULL &&
            (ty_is(t, PLUM_TY_INT) || ty_is(t, PLUM_TY_BOOL) || ty_is(t, PLUM_TY_STR))) {
            kinds[i] = ty_is(t, PLUM_TY_INT) ? 'i' : ty_is(t, PLUM_TY_BOOL) ? 'b' : 's';
            continue;
        }
        if (part->width != NULL || part->precision != NULL) {
            /* "{x:<{w}.{p}}": the width and precision, then the format */
            uint16_t n = 0;
            if (part->width != NULL) {
                compile_expr(c, part->width);
                n++;
            }
            if (part->precision != NULL) {
                compile_expr(c, part->precision);
                n++;
            }
            uint16_t k = constant(
                c, plum_obj(&plum_string_new(part->format, strlen(part->format))->obj), e->span);
            op2(c, PLUM_OP_TO_STRING_SIZED, k, n, part->expr->span.line);
            continue;
        }
        uint16_t fmt = NO_FORMAT;
        if (part->format != NULL) {
            fmt = constant(c, plum_obj(&plum_string_new(part->format, strlen(part->format))->obj),
                           e->span);
        }
        op1(c, PLUM_OP_TO_STRING, fmt, part->expr->span.line);
    }
}

static void compile_interp(Compiler *c, const PlumExpr *e) {
    size_t n = e->as.interp.count;
    if (n == 1) {
        compile_interp_parts(c, e, NULL);
        return;
    }
    char *kinds = plum_alloc(n + 1);
    compile_interp_parts(c, e, kinds);
    kinds[n] = '\0';
    if (strspn(kinds, "s") == n) {
        op1(c, PLUM_OP_BUILD_STRING, (uint16_t)n, e->span.line);
    } else {
        uint16_t k = constant(c, plum_obj(&plum_string_new(kinds, n)->obj), e->span);
        op2(c, PLUM_OP_BUILD_TEXT, (uint16_t)n, k, e->span.line);
    }
    plum_free(kinds);
}

/* ------------------------------------------------------------------ */
/* Building text                                                       */
/* ------------------------------------------------------------------ */

/* Is `e` str + str, which CONCAT joins? */
static bool is_str_plus(const PlumExpr *e) {
    return e->kind == PLUM_EXPR_BINARY && e->as.binary.op == PLUM_TOK_PLUS &&
           ty_is(e->as.binary.left->ty, PLUM_TY_STR) && ty_is(e->as.binary.right->ty, PLUM_TY_STR);
}

/* The pieces emit_text_pieces pushes for `e`: one for each operand of a
 * chain of str +, and one for each part of an interpolated string in it. */
static size_t text_pieces(const PlumExpr *e) {
    if (is_str_plus(e)) {
        return text_pieces(e->as.binary.left) + text_pieces(e->as.binary.right);
    }
    if (e->kind == PLUM_EXPR_INTERP && e->as.interp.count > 1) {
        return e->as.interp.count;
    }
    return 1;
}

/*
 * Push the strings whose concatenation is the str `e`, left to right,
 * leaving out the operand `skip` (the variable of x = x + ...), and return
 * how many. a + b + "c{x}" pushes a, b, "c" and x's text, for one
 * BUILD_STRING to join (or one APPEND_ to add to a variable), instead of a
 * new string for every +.
 */
static size_t emit_text_pieces(Compiler *c, const PlumExpr *e, const PlumExpr *skip) {
    if (e == skip) {
        return 0;
    }
    if (is_str_plus(e)) {
        size_t n = emit_text_pieces(c, e->as.binary.left, skip);
        return n + emit_text_pieces(c, e->as.binary.right, skip);
    }
    if (e->kind == PLUM_EXPR_INTERP && e->as.interp.count > 1) {
        compile_interp_parts(c, e, NULL);
        return e->as.interp.count;
    }
    compile_expr(c, e);
    return 1;
}

/* A chain of at least three strings joined by +: one BUILD_STRING. */
static bool compile_text_chain(Compiler *c, const PlumExpr *e) {
    if (!is_str_plus(e)) {
        return false;
    }
    size_t n = text_pieces(e);
    if (n < 3 || n > 0xFFFF) {
        return false;
    }
    emit_text_pieces(c, e, NULL);
    op1(c, PLUM_OP_BUILD_STRING, (uint16_t)n, e->span.line);
    return true;
}

/* Text of a value of this type runs no Plumlang code (no to_str()), and an
 * operator on it no method. */
static bool plain_data(const PlumTy *t) {
    return ty_is(t, PLUM_TY_INT) || ty_is(t, PLUM_TY_BYTE) || ty_is(t, PLUM_TY_FLOAT) ||
           ty_is(t, PLUM_TY_STR) || ty_is(t, PLUM_TY_BOOL) || ty_is(t, PLUM_TY_NONE);
}

/*
 * Can computing `e` change no variable? Literals, names, and operators and
 * interpolation on plain data: no call, so no code that could assign to a
 * module variable. (It may still throw, which changes nothing.)
 */
static bool changes_nothing(const PlumExpr *e) {
    switch (e->kind) {
    case PLUM_EXPR_INT:
    case PLUM_EXPR_FLOAT:
    case PLUM_EXPR_STRING:
    case PLUM_EXPR_BOOL:
    case PLUM_EXPR_NONE:
    case PLUM_EXPR_NAME:
        return true;
    case PLUM_EXPR_INTERP:
        for (size_t i = 0; i < e->as.interp.count; i++) {
            const PlumInterpPart *part = &e->as.interp.parts[i];
            const PlumExpr *x = part->expr;
            if (x != NULL && (!plain_data(x->ty) || !changes_nothing(x))) {
                return false;
            }
            if (part->width != NULL || part->precision != NULL) {
                return false; /* a width from a value may be out of range */
            }
        }
        return true;
    case PLUM_EXPR_UNARY:
        return plain_data(e->as.unary.operand->ty) && changes_nothing(e->as.unary.operand);
    case PLUM_EXPR_BINARY:
        return e->as.binary.op != PLUM_TOK_IN && plain_data(e->as.binary.left->ty) &&
               plain_data(e->as.binary.right->ty) && changes_nothing(e->as.binary.left) &&
               changes_nothing(e->as.binary.right);
    default:
        return false;
    }
}

/* The leftmost operand of a chain of str +. */
static const PlumExpr *chain_head(const PlumExpr *e) {
    while (is_str_plus(e)) {
        e = e->as.binary.left;
    }
    return e;
}

/*
 * x += text and x = x + text on a str local or module variable x: the
 * pieces of the text, then APPEND_LOCAL or APPEND_GLOBAL, which adds them
 * to x in place when x is the string's only owner (a loop building a text
 * a line at a time stays linear), and copies it otherwise. The pieces are
 * computed before x is read. That changes nothing for a local, which only
 * its own function can assign to; for a module variable, the text must
 * make no call that could. Emits it and returns true, or emits nothing and
 * returns false.
 */
static bool text_append(Compiler *c, const PlumStmt *s) {
    const PlumExpr *target = s->as.assign.target;
    const PlumExpr *value = s->as.assign.value;
    const PlumExpr *skip = NULL;
    if (!ty_is(target->ty, PLUM_TY_STR) || !ty_is(value->ty, PLUM_TY_STR)) {
        return false;
    }
    if (s->as.assign.op == PLUM_TOK_EQ) {
        /* x = x + ...: the x on the left is the string added to */
        skip = chain_head(value);
        if (skip == value || skip->kind != PLUM_EXPR_NAME || skip->symbol != target->symbol) {
            return false;
        }
    } else if (s->as.assign.op != PLUM_TOK_PLUS_EQ) {
        return false;
    }
    uint16_t slot;
    PlumOpcode o = PLUM_OP_APPEND_LOCAL;
    if (!plain_local(c, target, &slot)) {
        const PlumSymbol *sym = target->symbol;
        if (sym == NULL || !sym->global || !sym->has_slot || !changes_nothing(value)) {
            return false;
        }
        slot = (uint16_t)sym->slot;
        o = PLUM_OP_APPEND_GLOBAL;
    }
    size_t n = text_pieces(value) - (skip != NULL ? 1 : 0);
    if (n > 0xFFFF) {
        return false;
    }
    emit_text_pieces(c, value, skip);
    op2(c, o, slot, (uint16_t)n, s->span.line);
    return true;
}

static const PlumBranch *callee_decl(const PlumSymbol *sym) {
    if (sym == NULL || sym->kind != PLUM_SYM_FUNC || sym->decl == NULL ||
        sym->decl->kind != PLUM_STMT_BRANCH) {
        return NULL;
    }
    return &sym->decl->as.branch;
}

/* Arguments in parameter order: positional, named, then defaults. A
 * parameter whose bit is set in `raw` (a native's num) takes its argument
 * as it is, int or float. */
static void compile_args_raw(Compiler *c, const PlumExpr *call, const PlumTy *fty,
                             const PlumBranch *decl, uint64_t raw) {
    size_t n = fty->as.func.param_count;
    const PlumExpr *by_param[256] = {NULL};
    if (n > 255) {
        unsupported(c, call->span, "functions with more than 255 parameters", 36);
        return;
    }
    size_t positional = 0;
    for (size_t i = 0; i < call->as.call.arg_count; i++) {
        const PlumArg *arg = &call->as.call.args[i];
        size_t slot = positional;
        if (arg->name != NULL) {
            for (size_t k = 0; k < n; k++) {
                if (fty->as.func.params[k].name == arg->name) {
                    slot = k;
                }
            }
        } else {
            positional++;
        }
        if (slot < n) {
            by_param[slot] = arg->value;
        }
    }
    for (size_t k = 0; k < n; k++) {
        const PlumTy *want = fty->as.func.params[k].ty;
        if (by_param[k] != NULL && k < 64 && (raw >> k & 1)) {
            compile_expr(c, by_param[k]);
        } else if (by_param[k] != NULL) {
            compile_as(c, by_param[k], want);
        } else if (decl != NULL && decl->params[k].fallback != NULL) {
            /* resolved inside the function it belongs to (#290) */
            int depth = decl->params[k].symbol != NULL ? decl->params[k].symbol->function_depth
                                                       : c->fs->depth;
            int saved = c->fs->depth;
            c->fs->depth = depth;
            compile_as(c, decl->params[k].fallback, want);
            c->fs->depth = saved;
        } else {
            op(c, PLUM_OP_NONE, call->span.line); /* the checker reported it */
        }
    }
}

static void compile_args(Compiler *c, const PlumExpr *call, const PlumTy *fty,
                         const PlumBranch *decl) {
    compile_args_raw(c, call, fty, decl, 0);
}

/* math.sqrt(x), sqrt(x), text.upper(): a standard-library function. */
static void compile_native_call(Compiler *c, const PlumExpr *e, const PlumNativeFunction *fn,
                                bool method) {
    const PlumExpr *callee = e->as.call.callee;
    const PlumTy *fty = callee->ty;
    if (fty != NULL && fty->kind == PLUM_TY_OPTIONAL) {
        fty = fty->as.elem;
    }
    uint32_t line = e->span.line;
    uint64_t raw = 0;
    for (size_t k = 0; k < fty->as.func.param_count && k < 64; k++) {
        if (plum_native_param_is_num(fn, k + (method ? 1 : 0))) {
            raw |= (uint64_t)1 << k;
        }
    }
    size_t skip = 0;
    bool optional = method && callee->as.field.optional;
    if (method) {
        compile_expr(c, callee->as.field.object); /* self */
        if (optional) {
            skip = emit_jump(c, PLUM_OP_JUMP_IF_NONE_KEEP, line);
        }
    }
    compile_args_raw(c, e, fty, NULL, raw);
    uint16_t argc = (uint16_t)(fty->as.func.param_count + (method ? 1 : 0));
    op2(c, PLUM_OP_CALL_NATIVE, (uint16_t)plum_callee_native_id(callee, fn), argc, line);
    if (optional) {
        patch_jump(c, skip, e->span);
    }
}

/* math.PI, PI: a module's constant. */
static void compile_native_constant(Compiler *c, const PlumNativeConstant *k, PlumSpan span) {
    PlumValue v = k->kind == PLUM_NATIVE_INT     ? plum_int(k->i)
                  : k->kind == PLUM_NATIVE_FLOAT ? plum_float(k->f)
                  : k->kind == PLUM_NATIVE_STR   ? plum_str_value(k->s, strlen(k->s))
                                                 : plum_float(HUGE_VAL);
    emit_const(c, v, span);
}

static int builtin_id(const char *name) {
    for (int i = 0; i < PLUM_BUILTIN_COUNT; i++) {
        if (strcmp(plum_builtin_name((PlumBuiltin)i), name) == 0) {
            return i;
        }
    }
    return -1;
}

/* heap[T](key: f) or heap(key: f): an empty heap ordered by f, made by
 * the built-in from (none, f). */
static void compile_heap_key(Compiler *c, const PlumExpr *e, uint32_t line) {
    op(c, PLUM_OP_NONE, line);
    compile_expr(c, e->as.call.args[0].value);
    op2(c, PLUM_OP_CALL_BUILTIN, (uint16_t)PLUM_BUILTIN_HEAP, 2, line);
}

/* ------------------------------------------------------------------ */
/* Trees                                                               */
/* ------------------------------------------------------------------ */

/* A field of a tree, parents' first; `decl` is NULL for an error's message. */
typedef struct FieldSlot {
    const char *name;
    const PlumField *decl;
} FieldSlot;

static PlumSymbol *parent_of(const PlumSymbol *tree) {
    if (tree->decl == NULL || tree->decl->kind != PLUM_STMT_TREE) {
        return NULL;
    }
    const PlumStmt *s = tree->decl;
    for (size_t i = 0; i < s->as.tree.super_count; i++) {
        const PlumType *super = s->as.tree.supers[i];
        if (super->kind == PLUM_TYPE_NAME && super->as.name.symbol != NULL &&
            super->as.name.symbol->kind == PLUM_SYM_TREE) {
            return super->as.name.symbol;
        }
    }
    return NULL;
}

static bool is_builtin_error(const PlumSymbol *tree) {
    return tree->kind == PLUM_SYM_TREE && tree->decl == NULL;
}

/* Every field of `tree` in object order: the parents' first. */
static void tree_fields(const PlumSymbol *tree, FieldSlot *out, int *count, int max) {
    if (tree == NULL || *count >= max) {
        return;
    }
    if (is_builtin_error(tree)) {
        if (*count < max) {
            out[(*count)++] = (FieldSlot){"message", NULL}; /* every error has a message */
        }
        return;
    }
    tree_fields(parent_of(tree), out, count, max);
    const PlumStmt *s = tree->decl;
    for (size_t i = 0; i < s->as.tree.field_count && *count < max; i++) {
        out[(*count)++] = (FieldSlot){s->as.tree.fields[i].name, &s->as.tree.fields[i]};
    }
}

#define MAX_FIELDS 256

/* Is field `index` of `tree` declared weak? */
static bool field_weak(const PlumSymbol *tree, int index) {
    FieldSlot fields[MAX_FIELDS];
    int n = 0;
    tree_fields(tree, fields, &n, MAX_FIELDS);
    return index >= 0 && index < n && fields[index].decl != NULL && fields[index].decl->weak;
}

static int field_index(const PlumSymbol *tree, const char *name) {
    FieldSlot fields[MAX_FIELDS];
    int n = 0;
    tree_fields(tree, fields, &n, MAX_FIELDS);
    for (int i = 0; i < n; i++) {
        if (strcmp(fields[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

static PlumTreeInfo *tree_info(Compiler *c, PlumSymbol *tree);

/* The info of a built-in error tree, by name. */
static PlumTreeInfo *builtin_error_info(Compiler *c, const char *name) {
    PlumSymbol sym;
    memset(&sym, 0, sizeof sym);
    sym.kind = PLUM_SYM_TREE;
    sym.name = plum_intern_cstr(c->names, name);
    return tree_info(c, &sym);
}

/*
 * The key of a tree (or a kind's case) in the program's map: the name of
 * a built-in error; for a declared tree, its declaration, since two
 * modules may each have a tree of the same name.
 */
static const char *tree_key(Compiler *c, const PlumSymbol *tree, const char *suffix) {
    if (is_builtin_error(tree) && suffix == NULL) {
        return tree->name;
    }
    char key[96];
    snprintf(key, sizeof key, "%p%s%s", (const void *)tree->decl, suffix != NULL ? "." : "",
             suffix != NULL ? suffix : "");
    return plum_intern_cstr(c->names, key);
}

/* The one PlumTreeInfo for `tree` in this program, made with its parents. */
static PlumTreeInfo *tree_info(Compiler *c, PlumSymbol *tree) {
    void *found = NULL;
    const char *key = tree_key(c, tree, NULL);
    if (plum_map_get(&c->trees, key, strlen(key), &found)) {
        return found;
    }
    PlumTreeInfo *parent = NULL;
    if (is_builtin_error(tree)) {
        if (strcmp(tree->name, "Error") != 0) {
            /* ValueError, KeyError, ... all extend Error */
            parent = builtin_error_info(c, "Error");
        }
    } else if (parent_of(tree) != NULL) {
        parent = tree_info(c, parent_of(tree));
    }
    FieldSlot fields[MAX_FIELDS];
    const char *names[MAX_FIELDS];
    int n = 0;
    tree_fields(tree, fields, &n, MAX_FIELDS);
    for (int i = 0; i < n; i++) {
        names[i] = fields[i].name;
    }
    PlumTreeInfo *info = plum_tree_info_new(tree->name, parent, n, names);
    plum_map_set(&c->trees, key, strlen(key), info);
    if (!is_builtin_error(tree)) {
        TreeEntry entry = {tree, info};
        plum_array_push(&c->user_trees, entry);
    }
    return info;
}

/* Push a reference to `tree`'s info as a constant of the current chunk. */
static uint16_t tree_constant(Compiler *c, PlumSymbol *tree, PlumSpan span) {
    PlumTreeInfo *info = tree_info(c, tree);
    return constant(c, plum_retain(plum_obj(&info->obj)), span);
}

/* Does the field's declared type say float (so an int value widens)? */
static bool declared_float(const PlumType *t) {
    if (t != NULL && t->kind == PLUM_TYPE_OPTIONAL) {
        t = t->as.optional;
    }
    return t != NULL && t->kind == PLUM_TYPE_NAME && strcmp(t->as.name.name, "float") == 0;
}

/* Is the field's declared type Json or Json? (so a none in its value becomes a JSON null)? */
static bool declared_json(const PlumType *t, bool *optional) {
    *optional = t != NULL && t->kind == PLUM_TYPE_OPTIONAL;
    if (*optional) {
        t = t->as.optional;
    }
    return t != NULL && t->kind == PLUM_TYPE_NAME && t->as.name.module == NULL &&
           strcmp(t->as.name.name, "Json") == 0;
}

/* Tree(args): the fields in order, by position or name, else their defaults. */
static void compile_constructor(Compiler *c, const PlumExpr *e, PlumSymbol *tree, bool by_init) {
    FieldSlot fields[MAX_FIELDS];
    int n = 0;
    tree_fields(tree, fields, &n, MAX_FIELDS);
    const PlumExpr *given[MAX_FIELDS] = {NULL};
    int positional = 0;
    for (size_t i = 0; i < e->as.call.arg_count && !by_init; i++) {
        const PlumArg *arg = &e->as.call.args[i];
        int at = arg->name != NULL ? -1 : positional++;
        for (int k = 0; arg->name != NULL && k < n; k++) {
            if (strcmp(fields[k].name, arg->name) == 0) {
                at = k;
            }
        }
        if (at >= 0 && at < n) {
            given[at] = arg->value;
        }
    }
    for (int k = 0; k < n; k++) {
        const PlumExpr *v = given[k];
        if (v == NULL && fields[k].decl != NULL) {
            v = fields[k].decl->fallback;
        }
        if (v == NULL && fields[k].decl != NULL) {
            op(c, PLUM_OP_NONE, e->span.line); /* init sets it before anything reads it */
            continue;
        }
        if (v == NULL) {
            /* an error's message defaults to empty */
            emit_const(c, plum_obj(&plum_string_new("", 0)->obj), e->span);
            continue;
        }
        /* A default was resolved at the top of the file, where the tree is:
         * a lambda in it is one level down from there, wherever the object
         * is made (#290). */
        int saved = c->fs->depth;
        if (v != given[k]) {
            c->fs->depth = 0;
        }
        compile_expr(c, v);
        c->fs->depth = saved;
        if (fields[k].decl != NULL && declared_float(fields[k].decl->type) && int_like(v->ty)) {
            op(c, PLUM_OP_INT_TO_FLOAT, e->span.line);
        }
        bool optional = false;
        if (fields[k].decl != NULL && declared_json(fields[k].decl->type, &optional)) {
            emit_to_json(c, v->ty, optional, e->span.line);
        }
        if (fields[k].decl != NULL && fields[k].decl->weak) {
            op(c, PLUM_OP_WEAK, e->span.line); /* hold it without keeping it alive */
        }
    }
    op2(c, PLUM_OP_NEW_OBJECT, tree_constant(c, tree, e->span), (uint16_t)n, e->span.line);
}

/* The tree an expression's type is an object of (through T?), or NULL. */
static PlumSymbol *tree_of(const PlumTy *t) {
    if (t != NULL && t->kind == PLUM_TY_OPTIONAL) {
        t = t->as.elem;
    }
    return t != NULL && t->kind == PLUM_TY_TREE ? t->as.decl : NULL;
}

/*
 * Is `obj` (a name, self or super) an object of a tree held in a local
 * slot of the running function, not in a closure's cell? Its fields are
 * then read and changed through the slot (GET_FIELD_L, FIELD_ADD_INT_K).
 */
static bool object_local(Compiler *c, const PlumExpr *obj, uint16_t *slot) {
    if (!ty_is(obj->ty, PLUM_TY_TREE) ||
        (obj->kind != PLUM_EXPR_NAME && obj->kind != PLUM_EXPR_SELF &&
         obj->kind != PLUM_EXPR_SUPER)) {
        return false;
    }
    const PlumSymbol *sym = obj->symbol;
    if (sym == NULL || sym->kind == PLUM_SYM_NATIVE || !sym->has_slot || sym->global ||
        sym->captured || sym == c->fs->self || sym->function_depth != c->fs->depth) {
        return false;
    }
    *slot = (uint16_t)sym->slot;
    return true;
}

/* obj.field and obj?.field */
static void compile_field(Compiler *c, const PlumExpr *e) {
    const PlumExpr *obj = e->as.field.object;
    const PlumNativeConstant *constant_of = plum_expr_native_constant(e);
    if (constant_of != NULL) {
        compile_native_constant(c, constant_of, e->span);
        return;
    }
    if (obj->kind == PLUM_EXPR_NAME && obj->symbol != NULL &&
        obj->symbol->kind == PLUM_SYM_MODULE) {
        if (!compile_native_value(c, e)) {
            unsupported(c, e->span,
                        "a module's function as a value (call it, or wrap it in a lambda)", 36);
        }
        return;
    }
    if (isdigit((unsigned char)e->as.field.name[0])) {
        /* t.0, t?.1: a tuple's item */
        compile_expr(c, obj);
        size_t skip = 0;
        if (e->as.field.optional) {
            skip = emit_jump(c, PLUM_OP_JUMP_IF_NONE_KEEP, e->span.line);
        }
        op1(c, PLUM_OP_TUPLE_ITEM, (uint16_t)strtoul(e->as.field.name, NULL, 10), e->span.line);
        if (e->as.field.optional) {
            patch_jump(c, skip, e->span);
        }
        return;
    }
    PlumSymbol *tree = tree_of(obj->ty);
    int index = tree != NULL ? field_index(tree, e->as.field.name) : -1;
    PlumSymbol *kind = NULL;
    const PlumCase *cs = index < 0 ? named_case(e, &kind) : NULL;
    if (cs != NULL && cs->param_count == 0) {
        compile_case_value(c, NULL, e, kind, cs); /* Direction.North */
        return;
    }
    if (cs != NULL) {
        unsupported(c, e->span, "a kind case with values as a function (call it)", 36);
        return;
    }
    if (index < 0) {
        unsupported(c, e->span, "a method as a value (call it, or wrap it in a lambda)", 36);
        return;
    }
    uint16_t slot;
    if (!e->as.field.optional && object_local(c, obj, &slot)) {
        /* self.x: straight from the object in the local, no reference taken */
        op2(c, PLUM_OP_GET_FIELD_L, slot, (uint16_t)index, e->span.line);
        if (field_weak(tree, index)) {
            op(c, PLUM_OP_UNWEAK, e->span.line);
        }
        return;
    }
    if (obj->kind == PLUM_EXPR_SUPER) {
        load_symbol(c, obj->symbol, obj->span); /* super.field is self's field */
    } else {
        compile_expr(c, obj);
    }
    size_t skip = 0;
    if (e->as.field.optional) {
        skip = emit_jump(c, PLUM_OP_JUMP_IF_NONE_KEEP, e->span.line); /* none?.x is none */
    }
    op1(c, PLUM_OP_GET_FIELD, (uint16_t)index, e->span.line);
    if (field_weak(tree, index)) {
        op(c, PLUM_OP_UNWEAK, e->span.line); /* the object, or none if it's gone */
    }
    if (e->as.field.optional) {
        patch_jump(c, skip, e->span);
    }
}

/* ------------------------------------------------------------------ */
/* Methods                                                             */
/* ------------------------------------------------------------------ */

/* Methods are found by name at run time: each name has a number, and each
 * tree a table from those numbers to the functions it runs. */
static uint16_t method_id(Compiler *c, const char *name) {
    void *found = NULL;
    if (plum_map_get(&c->method_ids, name, strlen(name), &found)) {
        return (uint16_t)((intptr_t)found - 1);
    }
    int id = c->method_id_count++;
    plum_map_set(&c->method_ids, name, strlen(name), (void *)(intptr_t)(id + 1));
    return (uint16_t)id;
}

/* The declaration of method `name` in a tree or trait or what it extends,
 * with or without a body (for its parameters' defaults). */
static const PlumBranch *method_decl(const PlumSymbol *decl, const char *name, int depth) {
    (void)depth;
    if (decl == NULL || decl->decl == NULL) {
        return NULL;
    }
    PlumLineage all = {0};
    plum_lineage(decl, false, &all);
    const PlumBranch *found = NULL;
    for (size_t k = 0; k < all.len && found == NULL; k++) {
        const PlumStmt *s = all.items[k]->decl;
        if (s == NULL || (s->kind != PLUM_STMT_TREE && s->kind != PLUM_STMT_TRAIT)) {
            continue;
        }
        for (size_t i = 0; i < s->as.tree.method_count && found == NULL; i++) {
            if (strcmp(s->as.tree.methods[i].name, name) == 0) {
                found = &s->as.tree.methods[i];
            }
        }
    }
    plum_array_free(&all);
    return found;
}

/* A trait's default for `name`, searching the traits `decl` names. */
static const PlumBranch *trait_default(const PlumSymbol *decl, const char *name, int depth) {
    (void)depth;
    if (decl == NULL || decl->decl == NULL) {
        return NULL;
    }
    PlumLineage all = {0};
    plum_lineage(decl, true, &all);
    const PlumBranch *found = NULL;
    for (size_t i = 1; i < all.len && found == NULL; i++) { /* the traits, after decl */
        const PlumStmt *trait = all.items[i]->decl;
        if (trait == NULL) {
            continue;
        }
        for (size_t k = 0; k < trait->as.tree.method_count && found == NULL; k++) {
            const PlumBranch *m = &trait->as.tree.methods[k];
            if (strcmp(m->name, name) == 0 && (m->body != NULL || m->arrow != NULL)) {
                found = m;
            }
        }
    }
    plum_array_free(&all);
    return found;
}

/* The method `tree` runs for `name`: its own, a parent's, or a trait default. */
static const PlumBranch *method_impl(const PlumSymbol *tree, const char *name) {
    for (const PlumSymbol *t = tree; t != NULL && t->decl != NULL; t = parent_of(t)) {
        const PlumStmt *s = t->decl;
        for (size_t i = 0; i < s->as.tree.method_count; i++) {
            if (strcmp(s->as.tree.methods[i].name, name) == 0) {
                return &s->as.tree.methods[i];
            }
        }
    }
    for (const PlumSymbol *t = tree; t != NULL && t->decl != NULL; t = parent_of(t)) {
        const PlumBranch *m = trait_default(t, name, 0);
        if (m != NULL) {
            return m;
        }
    }
    return NULL;
}

static PlumFunction *method_function(const Compiler *c, const PlumBranch *decl) {
    for (size_t i = 0; i < c->methods.len; i++) {
        if (c->methods.items[i].decl == decl) {
            return c->methods.items[i].fn;
        }
    }
    return NULL;
}

/* Every trait `decl` takes on, through its parents and the traits' own traits. */
typedef PLUM_ARRAY(const char *) Names;

static void collect_traits(const PlumSymbol *decl, Names *out) {
    if (decl == NULL || decl->decl == NULL) {
        return;
    }
    PlumLineage all = {0};
    plum_lineage(decl, false, &all);
    for (size_t i = 1; i < all.len; i++) {
        if (all.items[i]->kind == PLUM_SYM_TRAIT) {
            plum_array_push(out, all.items[i]->name);
        }
    }
    plum_array_free(&all);
}

/* With every method compiled: each tree's table of what it runs. */
static void fill_method_tables(Compiler *c) {
    for (size_t i = 0; i < c->user_trees.len; i++) {
        PlumSymbol *tree = c->user_trees.items[i].sym;
        PlumTreeInfo *info = c->user_trees.items[i].info;
        int n = c->method_id_count;
        plum_free(info->methods); /* the REPL fills the tables again after each entry */
        plum_free(info->traits);
        info->method_count = n;
        info->methods = plum_alloc_zeroed(n > 0 ? (size_t)n : 1, sizeof(PlumFunction *));
        size_t cursor = 0;
        const PlumMapEntry *entry;
        while ((entry = plum_map_next(&c->method_ids, &cursor)) != NULL) {
            int id = (int)((intptr_t)entry->value - 1);
            const PlumBranch *m = method_impl(tree, entry->key);
            info->methods[id] = m != NULL ? method_function(c, m) : NULL;
        }
        Names traits = {0};
        collect_traits(tree, &traits);
        info->trait_count = (int)traits.len;
        info->traits = plum_alloc_zeroed(traits.len > 0 ? traits.len : 1, sizeof(const char *));
        for (size_t k = 0; k < traits.len; k++) {
            info->traits[k] = traits.items[k];
        }
        plum_array_free(&traits);
    }
}

/*
 * Make a function for each method of a tree or trait with a body, before
 * any code is compiled: a direct call (CALL_METHOD) names the function by
 * its place in the program's list, whichever is compiled first.
 */
static void declare_methods(Compiler *c, const PlumStmt *s) {
    for (size_t i = 0; i < s->as.tree.method_count; i++) {
        const PlumBranch *m = &s->as.tree.methods[i];
        if (m->body == NULL && m->arrow == NULL) {
            continue;
        }
        char name[160];
        snprintf(name, sizeof name, "%s.%s", s->as.tree.name, m->name);
        PlumFunction *fn =
            plum_function_new(plum_intern_cstr(c->names, name), (int)m->param_count + 1);
        MethodFn entry = {m, fn};
        plum_array_push(&c->methods, entry);
        method_id(c, m->name);
    }
    if (s->kind == PLUM_STMT_TREE && s->symbol != NULL && c->whole_program) {
        plum_array_push(&c->program_trees, s->symbol);
    }
}

/* Compile the methods of a tree or trait (the ones with a body). */
static void compile_methods(Compiler *c, const PlumStmt *s) {
    for (size_t i = 0; i < s->as.tree.method_count; i++) {
        const PlumBranch *m = &s->as.tree.methods[i];
        if (m->body == NULL && m->arrow == NULL) {
            continue;
        }
        compile_method_body(c, method_function(c, m), m);
    }
}

/* The number of method `m`'s function in the program's list, or -1. */
static int static_method_of(const Compiler *c, const PlumBranch *m) {
    for (size_t i = 0; i < c->methods.len; i++) {
        if (c->methods.items[i].decl == m) {
            return i <= 0xFFFF ? (int)i : -1;
        }
    }
    return -1;
}

/* Does `tree` extend `ancestor`, directly or through its parents? */
static bool extends_tree(const PlumSymbol *tree, const PlumSymbol *ancestor) {
    for (const PlumSymbol *t = parent_of(tree); t != NULL; t = parent_of(t)) {
        if (t == ancestor) {
            return true;
        }
    }
    return false;
}

/*
 * The method a call of `name` on an object of type `tree` runs, when it is
 * the same whatever tree the object really is: no tree in the program that
 * extends `tree` overrides it. Returns its function's number in the
 * program's list (CALL_METHOD's operand), or -1 if the object's own table
 * must decide at run time (INVOKE).
 */
static int static_method(Compiler *c, const PlumSymbol *tree, const char *name) {
    if (!c->whole_program || tree == NULL || tree->kind != PLUM_SYM_TREE || tree->decl == NULL) {
        return -1;
    }
    const PlumBranch *m = method_impl(tree, name);
    if (m == NULL) {
        return -1;
    }
    for (size_t i = 0; i < c->program_trees.len; i++) {
        const PlumSymbol *other = c->program_trees.items[i];
        if (other != tree && extends_tree(other, tree) && method_impl(other, name) != m) {
            return -1;
        }
    }
    return static_method_of(c, m);
}

static PlumTy *unwrap_optional(PlumTy *t) {
    return t != NULL && t->kind == PLUM_TY_OPTIONAL ? t->as.elem : t;
}

/* The tree or trait a receiver's type names (through T?), or NULL. */
static PlumSymbol *object_decl(const PlumTy *t) {
    t = unwrap_optional((PlumTy *)t);
    return t != NULL && (t->kind == PLUM_TY_TREE || t->kind == PLUM_TY_TRAIT) ? t->as.decl : NULL;
}

/*
 * The parameter type of the method `name` an operator calls on objects of
 * type `t` (plus for +, ...), if `t` is a tree or trait with that method
 * taking an `arg`; else NULL. The checker allowed exactly these.
 */
static const PlumTy *operator_param(const PlumTy *t, const char *name, const PlumTy *arg) {
    if (!ty_is(t, PLUM_TY_TREE) && !ty_is(t, PLUM_TY_TRAIT)) {
        return NULL;
    }
    const PlumBranch *m = method_decl(t->as.decl, name, 0);
    if (m == NULL || m->ty == NULL || m->ty->as.func.param_count != 1 ||
        !plum_ty_assignable(arg, m->ty->as.func.params[0].ty)) {
        return NULL;
    }
    return m->ty->as.func.params[0].ty;
}

/*
 * Does a list type hold (perhaps in lists inside it) objects whose type
 * has equals taking that type? Then every object in such a list has an
 * equals that takes any other, whatever tree it is.
 */
static bool items_have_equals(const PlumTy *list) {
    const PlumTy *t = list;
    while (ty_is(t, PLUM_TY_LIST)) {
        t = t->as.elem;
    }
    return t != list && operator_param(t, "equals", t) != NULL;
}

/* Is `t` a deque or a heap, which loops, `in` and `==` (on objects with
 * equals) read as a list: front to back, or in the order it pops? */
static bool read_as_list(const PlumTy *t) {
    return ty_is(t, PLUM_TY_DEQUE) || ty_is(t, PLUM_TY_HEAP);
}

/* The deque or heap on the stack, as a list (read_as_list). */
static void emit_as_list(Compiler *c, const PlumTy *t, uint32_t line) {
    op2(c, PLUM_OP_METHOD,
        ty_is(t, PLUM_TY_DEQUE) ? PLUM_METHOD_DEQUE_TO_LIST : PLUM_METHOD_HEAP_SORTED, 0, line);
}

/* Do a deque's or heap's items (or the items of lists in them) have equals? */
static bool elems_have_equals(const PlumTy *elem) {
    const PlumTy *t = elem;
    while (ty_is(t, PLUM_TY_LIST)) {
        t = t->as.elem;
    }
    return operator_param(t, "equals", t) != NULL;
}

/*
 * obj.method(args), obj?.method(args) and super.method(args). The
 * receiver goes first, as the method's self; INVOKE puts the method found
 * in the object's table under it.
 */
static void compile_invoke(Compiler *c, const PlumExpr *e) {
    const PlumExpr *callee = e->as.call.callee;
    const PlumExpr *obj = callee->as.field.object;
    const char *name = callee->as.field.name;
    PlumSymbol *decl = object_decl(obj->ty);
    const PlumTy *fty = unwrap_optional(callee->ty);
    if (decl == NULL || !ty_is(fty, PLUM_TY_FUNC)) {
        unsupported(c, e->span, "methods of this type", 36);
        return;
    }
    uint32_t line = e->span.line;
    uint16_t id = method_id(c, name);
    uint16_t argc = (uint16_t)fty->as.func.param_count;
    if (obj->kind == PLUM_EXPR_SUPER) {
        /* the parent's version, whatever the object's own tree is */
        load_symbol(c, obj->symbol, obj->span);
        compile_args(c, e, fty, method_decl(decl, name, 0));
        int direct = c->whole_program && method_impl(decl, name) != NULL
                         ? static_method_of(c, method_impl(decl, name))
                         : -1;
        if (direct >= 0) {
            op2(c, PLUM_OP_CALL_METHOD, (uint16_t)direct, argc, line);
            return;
        }
        op2(c, PLUM_OP_INVOKE_FROM, tree_constant(c, decl, e->span), id, line);
        plum_chunk_write_u16(chunk(c), argc, line);
        return;
    }
    compile_expr(c, obj);
    size_t skip = 0;
    if (callee->as.field.optional) {
        skip = emit_jump(c, PLUM_OP_JUMP_IF_NONE_KEEP, line); /* none?.m() is none */
    }
    compile_args(c, e, fty, method_decl(decl, name, 0));
    int direct = static_method(c, decl, name);
    if (direct >= 0) {
        op2(c, PLUM_OP_CALL_METHOD, (uint16_t)direct, argc, line); /* no table to look in */
    } else {
        op2(c, PLUM_OP_INVOKE, id, argc, line); /* the object's own tree decides */
    }
    if (callee->as.field.optional) {
        patch_jump(c, skip, e->span);
    }
}

/* Tree(args) for a tree with init: a new object, then init runs on it. */
static void compile_init_call(Compiler *c, const PlumExpr *e, PlumSymbol *tree,
                              const PlumBranch *init) {
    uint32_t line = e->span.line;
    int saved = c->fs->next_slot;
    uint16_t obj = new_local(c, NULL, e->span);
    compile_constructor(c, e, tree, true);
    op1(c, PLUM_OP_SET_LOCAL, obj, line);
    op1(c, PLUM_OP_GET_LOCAL, obj, line);
    compile_args(c, e, init->ty, init);
    const PlumBranch *runs = c->whole_program ? method_impl(tree, "init") : NULL;
    int direct = runs != NULL ? static_method_of(c, runs) : -1;
    if (direct >= 0) {
        op2(c, PLUM_OP_CALL_METHOD, (uint16_t)direct, (uint16_t)init->param_count, line);
    } else {
        op2(c, PLUM_OP_INVOKE_FROM, tree_constant(c, tree, e->span), method_id(c, "init"), line);
        plum_chunk_write_u16(chunk(c), (uint16_t)init->param_count, line);
    }
    op(c, PLUM_OP_POP, line);
    op1(c, PLUM_OP_GET_LOCAL, obj, line);
    c->fs->next_slot = saved;
}

/* ------------------------------------------------------------------ */
/* Kinds and match                                                     */
/* ------------------------------------------------------------------ */

/* The info of case `cs` of `kind` ("Shape.Circle"), made once per program. */
static PlumTreeInfo *case_info(Compiler *c, const PlumSymbol *kind, const PlumCase *cs) {
    char name[160];
    snprintf(name, sizeof name, "%s.%s", kind->name, cs->name);
    const char *interned = plum_intern_cstr(c->names, name);
    const char *key = tree_key(c, kind, cs->name);
    void *found = NULL;
    if (plum_map_get(&c->trees, key, strlen(key), &found)) {
        return found;
    }
    const char *names[MAX_FIELDS];
    int n = 0;
    for (size_t i = 0; i < cs->param_count && n < MAX_FIELDS; i++) {
        names[n++] = cs->params[i].name;
    }
    PlumTreeInfo *info = plum_tree_info_new(interned, NULL, n, names);
    info->kind = kind->name;
    plum_map_set(&c->trees, key, strlen(key), info);
    return info;
}

static const PlumCase *kind_case(const PlumSymbol *kind, const char *name) {
    const PlumStmt *s = kind->decl;
    for (size_t i = 0; s != NULL && i < s->as.kind.case_count; i++) {
        if (strcmp(s->as.kind.cases[i].name, name) == 0) {
            return &s->as.kind.cases[i];
        }
    }
    return NULL;
}

static uint16_t case_constant(Compiler *c, const PlumSymbol *kind, const PlumCase *cs,
                              PlumSpan span) {
    PlumTreeInfo *info = case_info(c, kind, cs);
    return constant(c, plum_retain(plum_obj(&info->obj)), span);
}

/* Kind.Case or Kind.Case(values): NULL unless `callee` names a case. */
static const PlumCase *named_case(const PlumExpr *callee, PlumSymbol **kind) {
    if (callee->kind != PLUM_EXPR_FIELD) {
        return NULL;
    }
    const PlumExpr *obj = callee->as.field.object;
    if (obj->kind != PLUM_EXPR_NAME || obj->symbol == NULL || obj->symbol->kind != PLUM_SYM_KIND) {
        return NULL;
    }
    *kind = obj->symbol;
    return kind_case(obj->symbol, callee->as.field.name);
}

/* Shape.Circle(1.0): a kind value with its contents in order. */
static void compile_case_value(Compiler *c, const PlumExpr *e, const PlumExpr *callee,
                               PlumSymbol *kind, const PlumCase *cs) {
    uint16_t n = 0;
    if (e != NULL) {
        compile_args(c, e, callee->ty, NULL);
        n = (uint16_t)cs->param_count;
    }
    op2(c, PLUM_OP_NEW_OBJECT, case_constant(c, kind, cs, callee->span), n, callee->span.line);
}

/* The case a pattern names (North, Circle(r), Direction.North), or NULL. */
static const PlumCase *pattern_case(const PlumExpr *p, PlumSymbol **kind) {
    const PlumSymbol *cs = p->kind == PLUM_EXPR_NAME   ? p->symbol
                           : p->kind == PLUM_EXPR_CALL ? p->as.call.callee->symbol
                                                       : NULL;
    if (cs != NULL && cs->kind == PLUM_SYM_CASE) {
        *kind = cs->owner;
        return kind_case(cs->owner, cs->name);
    }
    if (p->kind == PLUM_EXPR_FIELD) {
        return named_case(p, kind);
    }
    return NULL;
}

/*
 * One pattern against the subject in local `subject`: jumps to `fail` (to
 * be patched) when it doesn't fit; when it does, binds the case's values.
 * Returns false for a pattern that always fits (_).
 */
static bool compile_pattern(Compiler *c, const PlumExpr *p, uint16_t subject, size_t *fail) {
    uint32_t line = p->span.line;
    if (p->kind == PLUM_EXPR_WILDCARD) {
        return false;
    }
    if (p->kind == PLUM_EXPR_TUPLE) {
        /* each item against its own pattern, in its own hidden local; a
         * name binds the item */
        Jumps fails = {0};
        for (size_t i = 0; i < p->as.list.count; i++) {
            const PlumExpr *q = p->as.list.items[i];
            if (q->kind == PLUM_EXPR_WILDCARD) {
                continue;
            }
            op1(c, PLUM_OP_GET_LOCAL, subject, line);
            op1(c, PLUM_OP_TUPLE_ITEM, (uint16_t)i, line);
            if (q->kind == PLUM_EXPR_NAME && q->symbol != NULL &&
                q->symbol->kind == PLUM_SYM_BINDING) {
                op1(c, PLUM_OP_SET_LOCAL, new_local(c, q->symbol, q->span), line);
                box_if_captured(c, q->symbol, q->span);
                continue;
            }
            uint16_t item = new_local(c, NULL, q->span);
            op1(c, PLUM_OP_SET_LOCAL, item, line);
            size_t item_fail = 0;
            if (compile_pattern(c, q, item, &item_fail)) {
                plum_array_push(&fails, item_fail);
            }
        }
        if (fails.len == 0) {
            plum_array_free(&fails);
            return false; /* names and `_` only: it always fits */
        }
        size_t fits = emit_jump(c, PLUM_OP_JUMP, line);
        patch_jumps(c, &fails, p->span); /* an item that didn't fit: on to the next */
        *fail = emit_jump(c, PLUM_OP_JUMP, line);
        patch_jump(c, fits, p->span);
        return true;
    }
    PlumSymbol *kind = NULL;
    const PlumCase *cs = pattern_case(p, &kind);
    if (cs != NULL) {
        op1(c, PLUM_OP_GET_LOCAL, subject, line);
        op1(c, PLUM_OP_IS_TREE, case_constant(c, kind, cs, p->span), line);
        *fail = emit_jump(c, PLUM_OP_JUMP_IF_FALSE, line);
        for (size_t i = 0; p->kind == PLUM_EXPR_CALL && i < p->as.call.arg_count; i++) {
            const PlumExpr *bind = p->as.call.args[i].value;
            if (bind->kind != PLUM_EXPR_NAME || bind->symbol == NULL) {
                continue; /* _ */
            }
            op1(c, PLUM_OP_GET_LOCAL, subject, line);
            op1(c, PLUM_OP_GET_FIELD, (uint16_t)i, line);
            op1(c, PLUM_OP_SET_LOCAL, new_local(c, bind->symbol, bind->span), line);
            box_if_captured(c, bind->symbol, bind->span);
        }
        return true;
    }
    if (p->kind == PLUM_EXPR_RANGE) {
        /* low <= subject < high (or <= high) */
        op1(c, PLUM_OP_GET_LOCAL, subject, line);
        compile_expr(c, p->as.range.low);
        op(c, PLUM_OP_GE_INT, line);
        size_t low_fail = emit_jump(c, PLUM_OP_JUMP_IF_FALSE_KEEP, line);
        op(c, PLUM_OP_POP, line);
        op1(c, PLUM_OP_GET_LOCAL, subject, line);
        compile_expr(c, p->as.range.high);
        op(c, p->as.range.inclusive ? PLUM_OP_LE_INT : PLUM_OP_LT_INT, line);
        patch_jump(c, low_fail, p->span);
        *fail = emit_jump(c, PLUM_OP_JUMP_IF_FALSE, line);
        return true;
    }
    /* a literal or a root constant: equal values */
    op1(c, PLUM_OP_GET_LOCAL, subject, line);
    compile_expr(c, p);
    op(c, PLUM_OP_EQ, line);
    *fail = emit_jump(c, PLUM_OP_JUMP_IF_FALSE, line);
    return true;
}

/*
 * match subject { patterns => body ... else => body }
 *
 * The subject goes in a hidden local. Each arm tries its patterns in
 * order; the first that fits binds its names and runs the arm. A match
 * used as a value leaves the arm's value; otherwise it leaves none.
 */
static void compile_return(Compiler *c, const PlumExpr *e, uint32_t line);
static void compile_match_as(Compiler *c, const PlumExpr *e, bool tail);

static void compile_match(Compiler *c, const PlumExpr *e) {
    compile_match_as(c, e, false);
}

/* With `tail`, the match is the value of a return: each arm returns its
 * own value, so a call of the function itself in an arm is a tail call. */
static void compile_match_as(Compiler *c, const PlumExpr *e, bool tail) {
    uint32_t line = e->span.line;
    int saved = c->fs->next_slot;
    uint16_t subject = new_local(c, NULL, e->span);
    compile_expr(c, e->as.match.subject);
    op1(c, PLUM_OP_SET_LOCAL, subject, line);
    bool value = e->ty != NULL && e->ty->kind != PLUM_TY_NONE;
    PLUM_ARRAY(size_t) to_end = {0};
    for (size_t i = 0; i < e->as.match.arm_count; i++) {
        const PlumMatchArm *arm = &e->as.match.arms[i];
        int arm_slots = c->fs->next_slot;
        PLUM_ARRAY(size_t) to_body = {0};
        size_t next_arm = 0;
        bool always = arm->pattern_count == 0; /* else */
        for (size_t k = 0; k < arm->pattern_count && !always; k++) {
            size_t fail = 0;
            if (!compile_pattern(c, arm->patterns[k], subject, &fail)) {
                always = true;
                break;
            }
            if (k + 1 < arm->pattern_count) {
                plum_array_push(&to_body, emit_jump(c, PLUM_OP_JUMP, line));
                patch_jump(c, fail, arm->span); /* on to the next pattern */
            } else {
                next_arm = fail;
            }
        }
        if (always && next_arm != 0) {
            /* `a, _ =>`: the wildcard catches what the earlier patterns missed */
            plum_array_push(&to_body, emit_jump(c, PLUM_OP_JUMP, line));
            patch_jump(c, next_arm, arm->span);
            next_arm = 0;
        }
        for (size_t k = 0; k < to_body.len; k++) {
            patch_jump(c, to_body.items[k], arm->span);
        }
        plum_array_free(&to_body);
        if (value && arm->body->kind == PLUM_STMT_EXPR) {
            cover(c, arm->body->span.line); /* compile_stmt counts the other arms */
            if (tail) {
                compile_return(c, arm->body->as.expr, line);
            } else {
                compile_as(c, arm->body->as.expr, e->ty);
            }
        } else {
            compile_stmt(c, arm->body); /* a block, or `=> throw E()`, which doesn't come back */
            op(c, PLUM_OP_NONE, line);
            if (tail) {
                op(c, PLUM_OP_RETURN, line);
            }
        }
        c->fs->next_slot = arm_slots;
        if (!tail) {
            plum_array_push(&to_end, emit_jump(c, PLUM_OP_JUMP, line));
        }
        if (next_arm != 0) {
            patch_jump(c, next_arm, arm->span);
        }
        if (always) {
            break; /* arms after it can't be reached */
        }
    }
    op(c, PLUM_OP_NONE, line); /* no arm fit: only where the checker allows it */
    if (tail) {
        op(c, PLUM_OP_RETURN, line);
    }
    for (size_t k = 0; k < to_end.len; k++) {
        patch_jump(c, to_end.items[k], e->span);
    }
    plum_array_free(&to_end);
    c->fs->next_slot = saved;
}

/*
 * spawn f(args): the function and its arguments, then SPAWN makes them a
 * task. Methods, constructors and library functions are wrapped by hand:
 * spawn (() => ...)().
 */
static void compile_spawn(Compiler *c, const PlumExpr *e) {
    const PlumExpr *call = e->as.inner;
    const PlumExpr *callee = call->as.call.callee;
    PlumSymbol *sym = callee->kind == PLUM_EXPR_NAME ? callee->symbol : NULL;
    bool method;
    bool plain_function = ty_is(callee->ty, PLUM_TY_FUNC) && callee->kind != PLUM_EXPR_FIELD &&
                          plum_callee_native(callee, &method) == NULL &&
                          (sym == NULL || sym->kind == PLUM_SYM_FUNC || sym->kind == PLUM_SYM_VAR ||
                           sym->kind == PLUM_SYM_CONST || sym->kind == PLUM_SYM_PARAM ||
                           sym->kind == PLUM_SYM_LOOP || sym->kind == PLUM_SYM_BINDING);
    if (!plain_function) {
        unsupported(c, e->span,
                    "spawn of a method, constructor or library function (wrap it: "
                    "spawn (() => ...)())",
                    36);
        return;
    }
    compile_expr(c, callee);
    compile_args(c, call, callee->ty, callee_decl(sym));
    op1(c, PLUM_OP_SPAWN, (uint16_t)callee->ty->as.func.param_count, e->span.line);
}

static void compile_list(Compiler *c, const PlumExpr *e) {
    const PlumTy *elem = ty_is(e->ty, PLUM_TY_LIST) ? e->ty->as.elem : NULL;
    if (e->as.list.count > 0xFFFF) {
        plum_diag_error(c->diags, e->span, "E0602",
                        "a list literal can hold at most 65535 items; build it in a loop");
        return;
    }
    for (size_t i = 0; i < e->as.list.count; i++) {
        compile_as(c, e->as.list.items[i], elem);
    }
    op1(c, PLUM_OP_BUILD_LIST, (uint16_t)e->as.list.count, e->span.line);
}

static void compile_map(Compiler *c, const PlumExpr *e) {
    const PlumTy *k = ty_is(e->ty, PLUM_TY_MAP) ? e->ty->as.map.key : NULL;
    const PlumTy *v = ty_is(e->ty, PLUM_TY_MAP) ? e->ty->as.map.value : NULL;
    if (e->as.map.count > 0xFFFF) {
        plum_diag_error(c->diags, e->span, "E0602",
                        "a map literal can hold at most 65535 entries; build it in a loop");
        return;
    }
    for (size_t i = 0; i < e->as.map.count; i++) {
        compile_as(c, e->as.map.entries[i].key, k);
        compile_as(c, e->as.map.entries[i].value, v);
    }
    op1(c, PLUM_OP_BUILD_MAP, (uint16_t)e->as.map.count, e->span.line);
}

/* (a, b): each item as the type it has in `to` (or in the tuple's own
 * type), then BUILD_TUPLE. */
static void compile_tuple(Compiler *c, const PlumExpr *e, const PlumTy *to) {
    if (ty_is(to, PLUM_TY_OPTIONAL)) {
        to = to->as.elem;
    }
    if (!ty_is(to, PLUM_TY_TUPLE) || to->as.tuple.count != e->as.list.count) {
        to = ty_is(e->ty, PLUM_TY_TUPLE) ? e->ty : NULL;
    }
    for (size_t i = 0; i < e->as.list.count; i++) {
        compile_as(c, e->as.list.items[i], to != NULL ? to->as.tuple.items[i] : NULL);
    }
    op1(c, PLUM_OP_BUILD_TUPLE, (uint16_t)e->as.list.count, e->span.line);
}

/*
 * Taking a tuple apart into names: `plant (a, b) = v`, `(a, b) = (b, a)`,
 * `for (k, v) in pairs`. The values are pushed first, all of them, and
 * only then stored, last first, so `(a, b) = (b, a)` swaps. A tuple
 * written out, `(x, y)`, is pushed item by item and never made; any other
 * value is pushed whole and taken apart with UNPACK when its turn comes.
 */
typedef struct Unpacked {
    const PlumExpr *pattern; /* a name, `_`, or a TUPLE of them */
    bool whole;              /* a tuple on the stack, for UNPACK (else one item) */
} Unpacked;

typedef PLUM_ARRAY(Unpacked) UnpackPlan;

/* Push what `value` (of type `ty`) gives the items of `pattern`. */
static void push_unpacked(Compiler *c, const PlumExpr *pattern, const PlumExpr *value,
                          const PlumTy *ty, UnpackPlan *plan) {
    size_t n = pattern->as.list.count;
    if (ty_is(ty, PLUM_TY_OPTIONAL)) {
        ty = ty->as.elem;
    }
    if (value->kind == PLUM_EXPR_TUPLE && value->as.list.count == n) {
        for (size_t i = 0; i < n; i++) {
            const PlumExpr *p = pattern->as.list.items[i];
            const PlumExpr *v = value->as.list.items[i];
            const PlumTy *t =
                ty_is(ty, PLUM_TY_TUPLE) && ty->as.tuple.count == n ? ty->as.tuple.items[i] : v->ty;
            if (p->kind == PLUM_EXPR_TUPLE) {
                push_unpacked(c, p, v, t, plan);
            } else {
                compile_as(c, v, t);
                plum_array_push(plan, ((Unpacked){p, false}));
            }
        }
        return;
    }
    compile_as(c, value, ty);
    plum_array_push(plan, ((Unpacked){pattern, true}));
}

/* Pop the value on top into the name `p` (or drop it for `_`): a new
 * variable when `declare`, else an existing one. */
static void store_unpacked(Compiler *c, const PlumExpr *p, bool declare) {
    uint32_t line = p->span.line;
    PlumSymbol *sym = p->kind == PLUM_EXPR_NAME ? p->symbol : NULL;
    if (sym == NULL) {
        op(c, PLUM_OP_POP, line); /* _ */
    } else if (declare && !sym->global) {
        op1(c, PLUM_OP_SET_LOCAL, new_local(c, sym, p->span), line);
        box_if_captured(c, sym, p->span);
    } else {
        store_symbol(c, sym, p->span);
    }
}

/* Take the tuple on top apart into the names of `pattern`, last first. */
static void store_tuple(Compiler *c, const PlumExpr *pattern, bool declare) {
    size_t n = pattern->as.list.count;
    op1(c, PLUM_OP_UNPACK, (uint16_t)n, pattern->span.line);
    for (size_t i = n; i-- > 0;) {
        const PlumExpr *p = pattern->as.list.items[i];
        if (p->kind == PLUM_EXPR_TUPLE) {
            store_tuple(c, p, declare);
        } else {
            store_unpacked(c, p, declare);
        }
    }
}

/* Store what push_unpacked pushed, last first. */
static void store_plan(Compiler *c, UnpackPlan *plan, bool declare) {
    for (size_t i = plan->len; i-- > 0;) {
        if (plan->items[i].whole) {
            store_tuple(c, plan->items[i].pattern, declare);
        } else {
            store_unpacked(c, plan->items[i].pattern, declare);
        }
    }
    plum_array_free(plan);
}

/* `plant (a, b) = value` (declare) or `(a, b) = value`. */
static void compile_unpack(Compiler *c, const PlumExpr *pattern, const PlumExpr *value,
                           const PlumTy *ty, bool declare) {
    UnpackPlan plan = {0};
    push_unpacked(c, pattern, value, ty, &plan);
    store_plan(c, &plan, declare);
}

static void compile_index(Compiler *c, const PlumExpr *e) {
    const PlumExpr *obj = e->as.index.object, *idx = e->as.index.index;
    if (ty_is(obj->ty, PLUM_TY_MAP) || ty_is(obj->ty, PLUM_TY_COUNTER)) {
        /* a counter is a table too, and gives 0 for a value it hasn't counted */
        compile_expr(c, obj);
        compile_as(c, idx, ty_is(obj->ty, PLUM_TY_MAP) ? obj->ty->as.map.key : obj->ty->as.elem);
        op(c, PLUM_OP_INDEX_MAP, e->span.line);
        return;
    }
    uint16_t slot;
    if (idx->kind != PLUM_EXPR_RANGE && ty_is(obj->ty, PLUM_TY_LIST) &&
        plain_local(c, obj, &slot)) {
        /* Borrowed from its local (#122): only this function can assign to
         * the local, and computing the index doesn't, so reading it after
         * the index reads the same list. */
        uint16_t at;
        if (ty_is(idx->ty, PLUM_TY_INT) && plain_local(c, idx, &at)) {
            op2(c, PLUM_OP_INDEX_LIST_LL, slot, at, e->span.line);
            return;
        }
        compile_expr(c, idx);
        op1(c, PLUM_OP_INDEX_LIST_L, slot, e->span.line);
        return;
    }
    compile_expr(c, obj);
    if (idx->kind == PLUM_EXPR_RANGE) {
        /* xs[..3] starts at 0; xs[1..] ends at the end (flag 2) */
        if (idx->as.range.low != NULL) {
            compile_expr(c, idx->as.range.low);
        } else {
            emit_const(c, plum_int(0), e->span);
        }
        if (idx->as.range.high != NULL) {
            compile_expr(c, idx->as.range.high);
        } else {
            emit_const(c, plum_int(0), e->span);
        }
        op1(c, PLUM_OP_SLICE,
            (uint16_t)((idx->as.range.inclusive ? 1 : 0) | (idx->as.range.high == NULL ? 2 : 0)),
            e->span.line);
        return;
    }
    compile_expr(c, idx);
    op(c, ty_is(obj->ty, PLUM_TY_STR) ? PLUM_OP_INDEX_STR : PLUM_OP_INDEX_LIST, e->span.line);
}

/* A variable a method can change in place, or NULL. */
static PlumSymbol *place_of(Compiler *c, const PlumExpr *obj) {
    (void)c; /* any variable, here or captured: place_op picks the instruction */
    if (obj->kind != PLUM_EXPR_NAME || obj->symbol == NULL || !obj->symbol->has_slot) {
        return NULL;
    }
    return obj->symbol;
}

#define MAX_PATH 32

/*
 * grid[i][j]: a variable and the keys down from it, outermost first, when
 * every level is a list or map index (not a slice). NULL otherwise.
 */
static PlumSymbol *path_of(Compiler *c, const PlumExpr *e, const PlumExpr **keys, int *depth) {
    const PlumExpr *chain[MAX_PATH];
    int n = 0;
    while (e->kind == PLUM_EXPR_INDEX) {
        const PlumExpr *obj = e->as.index.object;
        if (n == MAX_PATH || e->as.index.index->kind == PLUM_EXPR_RANGE ||
            (!ty_is(obj->ty, PLUM_TY_LIST) && !ty_is(obj->ty, PLUM_TY_MAP))) {
            return NULL;
        }
        chain[n++] = e;
        e = obj;
    }
    PlumSymbol *base = place_of(c, e);
    if (base == NULL) {
        return NULL;
    }
    for (int i = 0; i < n; i++) {
        keys[i] = chain[n - 1 - i]; /* the INDEX nodes, outermost first */
    }
    *depth = n;
    return base;
}

/*
 * obj.field[i][j]: like path_of, for a path rooted at a field of a tree
 * object (not through ?.). Returns the object expression and the field.
 */
static const PlumExpr *field_path(const PlumExpr *e, const PlumExpr **keys, int *depth,
                                  int *field) {
    const PlumExpr *chain[MAX_PATH];
    int n = 0;
    while (e->kind == PLUM_EXPR_INDEX) {
        const PlumExpr *obj = e->as.index.object;
        if (n == MAX_PATH || e->as.index.index->kind == PLUM_EXPR_RANGE ||
            (!ty_is(obj->ty, PLUM_TY_LIST) && !ty_is(obj->ty, PLUM_TY_MAP))) {
            return NULL;
        }
        chain[n++] = e;
        e = obj;
    }
    if (e->kind != PLUM_EXPR_FIELD || e->as.field.optional ||
        ty_is(e->as.field.object->ty, PLUM_TY_OPTIONAL)) {
        return NULL;
    }
    PlumSymbol *tree = tree_of(e->as.field.object->ty);
    int index = tree != NULL ? field_index(tree, e->as.field.name) : -1;
    if (index < 0) {
        return NULL;
    }
    for (int i = 0; i < n; i++) {
        keys[i] = chain[n - 1 - i];
    }
    *depth = n;
    *field = index;
    return e->as.field.object;
}

/* The object a field path starts from; super stands for self. */
static void compile_object(Compiler *c, const PlumExpr *obj) {
    if (obj->kind == PLUM_EXPR_SUPER) {
        load_symbol(c, obj->symbol, obj->span);
    } else {
        compile_expr(c, obj);
    }
}

/* Push one path key, as a map key or a list position. */
static void compile_key(Compiler *c, const PlumExpr *index_node) {
    const PlumExpr *obj = index_node->as.index.object;
    if (ty_is(obj->ty, PLUM_TY_MAP)) {
        compile_as(c, index_node->as.index.index, obj->ty->as.map.key);
    } else {
        compile_expr(c, index_node->as.index.index);
    }
}

/* xs.method(args): in place on a variable, or on a temporary value. */
static void compile_method(Compiler *c, const PlumExpr *e) {
    const PlumExpr *callee = e->as.call.callee;
    const PlumExpr *obj = callee->as.field.object;
    bool optional = callee->as.field.optional; /* xs?.first(): none when xs is none */
    const PlumTy *fty = optional ? unwrap_optional(callee->ty) : callee->ty;
    const PlumTy *rty = optional ? unwrap_optional(obj->ty) : obj->ty;
    int r = plum_ty_receiver(rty);
    PlumMethodReceiver receiver = r >= 0 ? (PlumMethodReceiver)r : PLUM_RECEIVER_LIST;
    int m = plum_method_find(receiver, callee->as.field.name);
    if (m < 0 || !ty_is(fty, PLUM_TY_FUNC) || (optional && plum_method_mutates((PlumMethod)m))) {
        unsupported(c, e->span, "this method", 36);
        return;
    }
    if ((m == PLUM_METHOD_LIST_CONTAINS || m == PLUM_METHOD_LIST_INDEX_OF) &&
        items_have_equals(rty)) {
        /* objects with equals are found with it (the VM calls back) */
        m = m == PLUM_METHOD_LIST_CONTAINS ? PLUM_METHOD_LIST_CONTAINS_EQUALS
                                           : PLUM_METHOD_LIST_INDEX_OF_EQUALS;
    }
    if (m == PLUM_METHOD_LIST_SUM && ty_is(rty, PLUM_TY_LIST) &&
        ty_is(rty->as.elem, PLUM_TY_FLOAT)) {
        m = PLUM_METHOD_LIST_SUM_FLOAT; /* 0.0 for an empty list */
    }
    uint32_t line = e->span.line;
    uint16_t argc = (uint16_t)fty->as.func.param_count;
    if (optional) {
        /* the receiver, or none and nothing more: the arguments aren't computed */
        compile_expr(c, obj);
        size_t skip = emit_jump(c, PLUM_OP_JUMP_IF_NONE_KEEP, line);
        compile_args(c, e, fty, NULL);
        op2(c, PLUM_OP_METHOD, (uint16_t)m, argc, line);
        patch_jump(c, skip, e->span);
        return;
    }
    PlumSymbol *place = plum_method_mutates((PlumMethod)m) ? place_of(c, obj) : NULL;
    if (place == NULL && plum_method_mutates((PlumMethod)m) && obj->kind == PLUM_EXPR_INDEX) {
        /* m["k"].push(x): change the item inside the variable in place */
        const PlumExpr *keys[MAX_PATH];
        int depth = 0;
        PlumSymbol *base = path_of(c, obj, keys, &depth);
        if (base != NULL && argc < 256) {
            for (int i = 0; i < depth; i++) {
                compile_key(c, keys[i]);
            }
            compile_args(c, e, fty, NULL);
            uint16_t n;
            PlumOpcode o = place_op(c, base, PLUM_OP_METHOD_PATH_LOCAL, PLUM_OP_METHOD_PATH_GLOBAL,
                                    PLUM_OP_METHOD_PATH_CAPTURE, &n);
            op2(c, o, n, (uint16_t)m, line);
            plum_chunk_write_u16(chunk(c), (uint16_t)((depth << 8) | argc), line);
            return;
        }
    }
    if (place == NULL && plum_method_mutates((PlumMethod)m) && argc < 256) {
        /* self.items.push(x): change the list in the object's field */
        const PlumExpr *keys[MAX_PATH];
        int depth = 0, field = 0;
        const PlumExpr *object = field_path(obj, keys, &depth, &field);
        if (object != NULL) {
            compile_object(c, object);
            for (int i = 0; i < depth; i++) {
                compile_key(c, keys[i]);
            }
            compile_args(c, e, fty, NULL);
            op2(c, PLUM_OP_METHOD_PATH_FIELD, (uint16_t)field, (uint16_t)m, line);
            plum_chunk_write_u16(chunk(c), (uint16_t)((depth << 8) | argc), line);
            return;
        }
    }
    if (place == NULL) {
        compile_expr(c, obj);
    }
    compile_args(c, e, fty, NULL);
    if (place == NULL) {
        op2(c, PLUM_OP_METHOD, (uint16_t)m, argc, line);
        return;
    }
    uint16_t n;
    PlumOpcode o =
        place_op(c, place, PLUM_OP_METHOD_LOCAL, PLUM_OP_METHOD_GLOBAL, PLUM_OP_METHOD_CAPTURE, &n);
    op2(c, o, n, (uint16_t)m, line);
    plum_chunk_write_u16(chunk(c), argc, line);
}

/* ------------------------------------------------------------------ */
/* Inlining (#120)                                                     */
/* ------------------------------------------------------------------ */

/* The most syntax-tree nodes a function's expression may have to be
 * inlined: bigger ones cost more to repeat than a call does. */
#define INLINE_MAX_NODES 16

static bool plain_number(const PlumTy *t) {
    return ty_is(t, PLUM_TY_INT) || ty_is(t, PLUM_TY_FLOAT) || ty_is(t, PLUM_TY_BOOL);
}

/* Is `sym` one of `b`'s parameters? */
static bool is_param_of(const PlumBranch *b, const PlumSymbol *sym) {
    for (size_t i = 0; i < b->param_count; i++) {
        if (b->params[i].symbol == sym) {
            return true;
        }
    }
    return false;
}

/*
 * Can `e`, in the body of `b`, be computed in the caller's place? Only
 * when it can't fail, so that no error ever comes from inside an inlined
 * call, and a stack trace never misses a frame: literals, the parameters,
 * not / and / or, comparisons of numbers, float arithmetic (+ - * / never
 * fail on floats), and & | ^ ~ on ints. Int + - * can overflow, so they
 * aren't. Counts the nodes in *nodes.
 */
static bool inlinable(const PlumExpr *e, const PlumBranch *b, int *nodes) {
    if (++*nodes > INLINE_MAX_NODES || !plain_number(e->ty)) {
        return false;
    }
    switch (e->kind) {
    case PLUM_EXPR_INT:
    case PLUM_EXPR_FLOAT:
    case PLUM_EXPR_BOOL:
        return true;
    case PLUM_EXPR_NAME:
        return e->symbol != NULL && e->symbol->kind == PLUM_SYM_PARAM && !e->symbol->captured &&
               is_param_of(b, e->symbol) && plum_expr_native_constant(e) == NULL;
    case PLUM_EXPR_UNARY: {
        const PlumExpr *x = e->as.unary.operand;
        bool ok = (e->as.unary.op == PLUM_TOK_NOT && ty_is(x->ty, PLUM_TY_BOOL)) ||
                  (e->as.unary.op == PLUM_TOK_MINUS &&
                   (ty_is(x->ty, PLUM_TY_FLOAT) || x->kind == PLUM_EXPR_INT)) ||
                  (e->as.unary.op == PLUM_TOK_TILDE && ty_is(x->ty, PLUM_TY_INT));
        return ok && inlinable(x, b, nodes);
    }
    case PLUM_EXPR_BINARY: {
        const PlumExpr *l = e->as.binary.left, *r = e->as.binary.right;
        PlumTokenKind tok = e->as.binary.op;
        bool ok;
        switch (tok) {
        case PLUM_TOK_AND:
        case PLUM_TOK_OR:
            ok = ty_is(l->ty, PLUM_TY_BOOL) && ty_is(r->ty, PLUM_TY_BOOL);
            break;
        case PLUM_TOK_PLUS:
        case PLUM_TOK_MINUS:
        case PLUM_TOK_STAR:
        case PLUM_TOK_SLASH:
            ok = ty_is(e->ty, PLUM_TY_FLOAT) && !ty_is(l->ty, PLUM_TY_BOOL) &&
                 !ty_is(r->ty, PLUM_TY_BOOL);
            break;
        case PLUM_TOK_AMP:
        case PLUM_TOK_PIPE:
        case PLUM_TOK_CARET:
            ok = ty_is(l->ty, PLUM_TY_INT) && ty_is(r->ty, PLUM_TY_INT);
            break;
        default:
            ok = number_comparison(e) >= 0;
            break;
        }
        return ok && inlinable(l, b, nodes) && inlinable(r, b, nodes);
    }
    default:
        return false;
    }
}

/* The expression a declared function returns, if its body is only that:
 * `=> expr` or `{ return expr }`. */
static const PlumExpr *returned_expr(const PlumBranch *b) {
    if (b->arrow != NULL) {
        return b->arrow;
    }
    if (b->body == NULL || b->body->kind != PLUM_STMT_BLOCK || b->body->as.block.count != 1) {
        return NULL;
    }
    const PlumStmt *only = b->body->as.block.stmts[0];
    return only->kind == PLUM_STMT_RETURN ? only->as.expr : NULL;
}

/*
 * f(args) where f is a small declared function whose body can't fail
 * (inlinable): compile its expression here instead of calling it. The
 * arguments are computed as for a call, in order, into hidden slots that
 * stand for the parameters; an argument that is already a plain local is
 * read where it is. Emits it and returns true, or emits nothing and
 * returns false.
 */
static bool compile_inline_call(Compiler *c, const PlumExpr *e, const PlumBranch *b,
                                const PlumTy *fty) {
    const PlumExpr *body = returned_expr(b);
    int nodes = 0;
    if (c->covering || body == NULL || b->param_count > 8 || !inlinable(body, b, &nodes) ||
        fty->as.func.result == NULL || !plain_number(fty->as.func.result)) {
        return false;
    }
    for (size_t i = 0; i < b->param_count; i++) {
        PlumSymbol *p = b->params[i].symbol;
        if (p == NULL || !plain_number(p->ty) || p->captured) {
            return false;
        }
    }
    /* Positional arguments, one per parameter, that are plain locals of
     * the caller are used where they are; anything else is computed. */
    bool direct = e->as.call.arg_count == b->param_count;
    for (size_t i = 0; direct && i < e->as.call.arg_count; i++) {
        uint16_t slot;
        direct = e->as.call.args[i].name == NULL &&
                 plain_local(c, e->as.call.args[i].value, &slot) &&
                 !widens(e->as.call.args[i].value->ty, b->params[i].symbol->ty);
    }
    struct Saved {
        int slot;
        bool has_slot;
        int depth;
    } saved[8];
    int next_slot = c->fs->next_slot;
    uint16_t slots[8];
    if (direct) {
        for (size_t i = 0; i < b->param_count; i++) {
            plain_local(c, e->as.call.args[i].value, &slots[i]);
        }
    } else {
        compile_args(c, e, fty, b);
        for (size_t i = 0; i < b->param_count; i++) {
            slots[i] = new_local(c, NULL, e->span);
        }
        for (size_t i = b->param_count; i-- > 0;) {
            op1(c, PLUM_OP_SET_LOCAL, slots[i], e->span.line);
        }
    }
    for (size_t i = 0; i < b->param_count; i++) {
        PlumSymbol *p = b->params[i].symbol;
        saved[i] = (struct Saved){p->slot, p->has_slot, p->function_depth};
        p->slot = slots[i];
        p->has_slot = true;
        p->function_depth = c->fs->depth;
    }
    uint32_t outer_line = c->inline_line;
    if (outer_line == 0) {
        c->inline_line = e->span.line;
    }
    compile_as(c, body, fty->as.func.result);
    c->inline_line = outer_line;
    for (size_t i = 0; i < b->param_count; i++) {
        PlumSymbol *p = b->params[i].symbol;
        p->slot = saved[i].slot;
        p->has_slot = saved[i].has_slot;
        p->function_depth = saved[i].depth;
    }
    c->fs->next_slot = next_slot; /* the hidden slots are free again */
    return true;
}

/* Is `e` a call of the declared function being compiled, by its name? */
static bool self_call(Compiler *c, const PlumExpr *e) {
    if (e->kind != PLUM_EXPR_CALL || e->as.call.callee->kind != PLUM_EXPR_NAME) {
        return false;
    }
    const PlumSymbol *sym = e->as.call.callee->symbol;
    return sym != NULL && sym->kind == PLUM_SYM_FUNC && sym->global && sym->has_slot &&
           c->fs->decl != NULL && callee_decl(sym) == c->fs->decl;
}

/* Is type_of(x) x's static type? Not for an object of a tree, trait or
 * kind, whose own tree or kind (a subtree, an error's tree) is known only
 * when it runs. */
static bool type_of_is_static(const PlumTy *t) {
    return t != NULL && !plum_ty_is_loose(t) && t->kind != PLUM_TY_TREE &&
           t->kind != PLUM_TY_TRAIT && t->kind != PLUM_TY_KIND;
}

/* A call; with `tail`, the value of a return statement that may reuse the
 * running frame when it is a call of the function itself (TAIL_SELF). */
static void compile_call_as(Compiler *c, const PlumExpr *e, bool tail);

static void compile_call(Compiler *c, const PlumExpr *e) {
    compile_call_as(c, e, false);
}

static void compile_call_as(Compiler *c, const PlumExpr *e, bool tail) {
    const PlumExpr *callee = e->as.call.callee;
    PlumSymbol *sym = callee->kind == PLUM_EXPR_NAME ? callee->symbol : NULL;
    uint32_t line = e->span.line;

    if (callee->kind == PLUM_EXPR_INDEX && callee->as.index.object->kind == PLUM_EXPR_NAME &&
        callee->as.index.object->symbol != NULL &&
        callee->as.index.object->symbol->kind == PLUM_SYM_BUILTIN_TYPE &&
        strcmp(callee->as.index.object->symbol->name, "Channel") == 0) {
        /* Channel[T](capacity) */
        uint16_t argc = (uint16_t)(e->as.call.arg_count > 0 ? 1 : 0);
        if (argc > 0) {
            compile_expr(c, e->as.call.args[0].value);
        }
        op2(c, PLUM_OP_CALL_NATIVE,
            (uint16_t)plum_native_id(plum_native_function(&plum_module_tasks, "new_channel")), argc,
            line);
        return;
    }

    if (callee->kind == PLUM_EXPR_INDEX && callee->as.index.object->kind == PLUM_EXPR_NAME &&
        callee->as.index.object->symbol != NULL &&
        callee->as.index.object->symbol->kind == PLUM_SYM_BUILTIN_TYPE &&
        (strcmp(callee->as.index.object->symbol->name, "set") == 0 ||
         strcmp(callee->as.index.object->symbol->name, "deque") == 0 ||
         strcmp(callee->as.index.object->symbol->name, "heap") == 0 ||
         strcmp(callee->as.index.object->symbol->name, "counter") == 0)) {
        /* set[T](), deque[T](), heap[T]() and counter[T](): empty;
         * heap[T](key: f), empty and ordered by f */
        int id = builtin_id(callee->as.index.object->symbol->name);
        if (id == PLUM_BUILTIN_HEAP && e->as.call.arg_count == 1) {
            compile_heap_key(c, e, line);
            return;
        }
        op2(c, PLUM_OP_CALL_BUILTIN, (uint16_t)id, 0, line);
        return;
    }

    bool method = false;
    const PlumNativeFunction *native = plum_callee_native(callee, &method);
    if (native != NULL) {
        compile_native_call(c, e, native, method);
        return;
    }

    if (sym != NULL && (sym->kind == PLUM_SYM_BUILTIN_FUNC || sym->kind == PLUM_SYM_BUILTIN_TYPE)) {
        int id = builtin_id(sym->name);
        if (id < 0) {
            unsupported(c, e->span, "this built-in", 36);
            return;
        }
        if (id == PLUM_BUILTIN_HEAP && e->as.call.arg_count == 1 &&
            e->as.call.args[0].name != NULL) {
            compile_heap_key(c, e, line); /* heap(key: f), its type from context */
            return;
        }
        if (id == PLUM_BUILTIN_LIST) {
            /* list(a..b): the range's ends, whether it includes b, and
             * the step if it has one */
            const PlumExpr *r = e->as.call.args[0].value;
            compile_expr(c, r->as.range.low);
            compile_expr(c, r->as.range.high);
            op(c, r->as.range.inclusive ? PLUM_OP_TRUE : PLUM_OP_FALSE, line);
            if (r->as.range.step != NULL) {
                compile_expr(c, r->as.range.step);
            }
            op2(c, PLUM_OP_CALL_BUILTIN, (uint16_t)id, r->as.range.step != NULL ? 4 : 3, line);
            return;
        }
        if (id == PLUM_BUILTIN_TYPE_OF && e->as.call.arg_count == 1 &&
            type_of_is_static(e->as.call.args[0].value->ty)) {
            /* type_of(x): x's type as the checker knows it (spec 7) */
            const PlumExpr *arg = e->as.call.args[0].value;
            char name[256];
            plum_ty_text(arg->ty, name, sizeof name);
            compile_expr(c, arg);
            op(c, PLUM_OP_POP, line);
            emit_const(c, plum_obj(&plum_string_new(name, strlen(name))->obj), e->span);
            return;
        }
        uint16_t slot;
        if (id == PLUM_BUILTIN_LEN && e->as.call.arg_count == 1 &&
            plain_local(c, e->as.call.args[0].value, &slot)) {
            op1(c, PLUM_OP_LEN_L, slot, line); /* the local isn't pushed or counted (#122) */
            return;
        }
        for (size_t i = 0; i < e->as.call.arg_count; i++) {
            compile_expr(c, e->as.call.args[i].value);
        }
        op2(c, PLUM_OP_CALL_BUILTIN, (uint16_t)id, (uint16_t)e->as.call.arg_count, line);
        return;
    }
    if (sym != NULL && sym->kind == PLUM_SYM_TREE) {
        const PlumBranch *init = is_builtin_error(sym) ? NULL : method_impl(sym, "init");
        if (init != NULL) {
            compile_init_call(c, e, sym, init);
        } else {
            compile_constructor(c, e, sym, false);
        }
        return;
    }
    PlumSymbol *kind = NULL;
    const PlumCase *cs = named_case(callee, &kind);
    if (cs != NULL) {
        compile_case_value(c, e, callee, kind, cs);
        return;
    }
    if (callee->kind == PLUM_EXPR_FIELD && !isdigit((unsigned char)callee->as.field.name[0])) {
        const PlumTy *rty = callee->as.field.object->ty;
        if (callee->as.field.optional) {
            rty = unwrap_optional((PlumTy *)rty); /* xs?.first() */
        }
        if (plum_ty_receiver(rty) >= 0) {
            compile_method(c, e);
            return;
        }
        PlumSymbol *tree = tree_of(rty);
        bool field = tree != NULL && field_index(tree, callee->as.field.name) >= 0;
        if (!field) {
            compile_invoke(c, e);
            return;
        }
        /* a field holding a function: called like any function value below */
    }
    const PlumTy *fty = callee->ty;
    if (callee->kind == PLUM_EXPR_FIELD && callee->as.field.optional &&
        ty_is(fty, PLUM_TY_OPTIONAL) && ty_is(fty->as.elem, PLUM_TY_FUNC)) {
        /* box?.f(x), f a field holding a function: none when box is none,
         * and the arguments aren't computed */
        fty = fty->as.elem;
        compile_expr(c, callee);
        size_t skip = emit_jump(c, PLUM_OP_JUMP_IF_NONE_KEEP, line);
        compile_args(c, e, fty, NULL);
        op1(c, PLUM_OP_CALL, (uint16_t)fty->as.func.param_count, line);
        patch_jump(c, skip, e->span);
        return;
    }
    if (!ty_is(fty, PLUM_TY_FUNC)) {
        unsupported(c, e->span, "this kind of call", 36);
        return;
    }
    if (sym != NULL && sym->kind == PLUM_SYM_FUNC && sym->global && sym->has_slot &&
        sym != c->fs->self) {
        /* A declared function, called by name: it stays in its global,
         * and a function calling itself needn't even read that. */
        const PlumBranch *decl = callee_decl(sym);
        if (decl != NULL && decl != c->fs->decl && compile_inline_call(c, e, decl, fty)) {
            return;
        }
        compile_args(c, e, fty, decl);
        uint16_t argc = (uint16_t)fty->as.func.param_count;
        if (self_call(c, e)) {
            op1(c, tail ? PLUM_OP_TAIL_SELF : PLUM_OP_CALL_SELF, argc, line);
        } else {
            op2(c, PLUM_OP_CALL_GLOBAL, (uint16_t)sym->slot, argc, line);
        }
        return;
    }
    compile_expr(c, callee);
    compile_args(c, e, fty, callee_decl(sym));
    op1(c, PLUM_OP_CALL, (uint16_t)fty->as.func.param_count, line);
}

static void compile_function(Compiler *c, PlumFunction *fn, const PlumBranch *b, int depth,
                             const PlumTy *result, PlumSymbol *self);
static void compile_function_body(Compiler *c, PlumFunction *fn, const PlumParam *params,
                                  size_t param_count, const PlumExpr *arrow, const PlumStmt *body,
                                  int depth, const PlumTy *result, PlumSymbol *self,
                                  PlumSymbol *receiver, const PlumBranch *decl);

/* Push `fn` as a value: a plain function, or a closure if it captures. */
static void emit_function_value(Compiler *c, PlumFunction *fn, PlumSpan span) {
    bool closure = fn->capture_count > 0;
    uint16_t k = constant(c, plum_obj(&fn->obj), span);
    op1(c, closure ? PLUM_OP_MAKE_CLOSURE : PLUM_OP_CONST, k, span.line);
}

/*
 * time.clock (or clock, seeded by name) as a value: a function that calls
 * it with its own arguments, as `() => time.clock()` would be (#294). A
 * function with more than 8 parameters stays E0601.
 */
static bool compile_native_value(Compiler *c, const PlumExpr *e) {
    bool method = false;
    const PlumNativeFunction *native = plum_callee_native(e, &method);
    const PlumTy *fty = e->ty;
    if (native == NULL || method || !ty_is(fty, PLUM_TY_FUNC) || fty->as.func.param_count > 8) {
        return false;
    }
    size_t n = fty->as.func.param_count;
    /* The body module.f(p0, p1, ...), as a syntax tree for the time it is
     * compiled. */
    PlumSymbol syms[8];
    PlumParam params[8];
    PlumExpr names[8];
    PlumArg args[8];
    PlumExpr call;
    memset(syms, 0, sizeof syms);
    memset(params, 0, sizeof params);
    memset(names, 0, sizeof names);
    memset(args, 0, sizeof args);
    memset(&call, 0, sizeof call);
    for (size_t k = 0; k < n; k++) {
        char pname[8];
        snprintf(pname, sizeof pname, "p%u", (unsigned)k);
        syms[k].kind = PLUM_SYM_PARAM;
        syms[k].name = plum_intern_cstr(c->names, pname);
        syms[k].span = e->span;
        syms[k].function_depth = c->fs->depth + 1;
        syms[k].ty = fty->as.func.params[k].ty;
        params[k].name = syms[k].name;
        params[k].span = e->span;
        params[k].symbol = &syms[k];
        names[k].kind = PLUM_EXPR_NAME;
        names[k].span = e->span;
        names[k].as.name = syms[k].name;
        names[k].symbol = &syms[k];
        names[k].ty = syms[k].ty;
        args[k].value = &names[k];
        args[k].span = e->span;
    }
    call.kind = PLUM_EXPR_CALL;
    call.span = e->span;
    call.ty = fty->as.func.result;
    call.as.call.callee = (PlumExpr *)e;
    call.as.call.args = args;
    call.as.call.arg_count = n;

    char name[96];
    if (e->kind == PLUM_EXPR_FIELD) {
        snprintf(name, sizeof name, "%s.%s", e->as.field.object->as.name, native->name);
    } else {
        snprintf(name, sizeof name, "%s", native->name);
    }
    PlumFunction *fn = plum_function_new(plum_intern_cstr(c->names, name), (int)n);
    plum_retain(plum_obj(&fn->obj));
    compile_function_body(c, fn, params, n, &call, NULL, c->fs->depth + 1, fty->as.func.result,
                          NULL, NULL, NULL);
    emit_function_value(c, fn, e->span);
    plum_release(plum_obj(&fn->obj));
    return true;
}

static void compile_lambda(Compiler *c, const PlumExpr *e) {
    char name[32];
    snprintf(name, sizeof name, "<lambda:%u>", (unsigned)e->span.line);
    const char *interned = plum_intern_cstr(c->names, name);
    PlumFunction *fn = plum_function_new(interned, (int)e->as.lambda.param_count);
    const PlumTy *result = ty_is(e->ty, PLUM_TY_FUNC) ? e->ty->as.func.result : NULL;
    plum_retain(plum_obj(&fn->obj));
    compile_function_body(c, fn, e->as.lambda.params, e->as.lambda.param_count, e->as.lambda.body,
                          e->as.lambda.block, c->fs->depth + 1, result, NULL, NULL, NULL);
    emit_function_value(c, fn, e->span); /* the constant pool takes one reference */
    plum_release(plum_obj(&fn->obj));
}

static void compile_expr(Compiler *c, const PlumExpr *e) {
    uint32_t line = e->span.line;
    switch (e->kind) {
    case PLUM_EXPR_INT:
        emit_const(c, plum_int(e->as.i), e->span);
        return;
    case PLUM_EXPR_FLOAT:
        emit_const(c, plum_float(e->as.f), e->span);
        return;
    case PLUM_EXPR_STRING:
        emit_const(c, plum_obj(&plum_string_new(e->as.str.chars, e->as.str.len)->obj), e->span);
        return;
    case PLUM_EXPR_INTERP:
        compile_interp(c, e);
        return;
    case PLUM_EXPR_BOOL:
        op(c, e->as.b ? PLUM_OP_TRUE : PLUM_OP_FALSE, line);
        return;
    case PLUM_EXPR_NONE:
        op(c, PLUM_OP_NONE, line);
        return;
    case PLUM_EXPR_NAME: {
        const PlumNativeConstant *k = plum_expr_native_constant(e);
        if (k != NULL) {
            compile_native_constant(c, k, e->span);
            return;
        }
        if (e->symbol != NULL && e->symbol->kind == PLUM_SYM_NATIVE) {
            if (!compile_native_value(c, e)) {
                unsupported(c, e->span,
                            "a module's function as a value (call it, or wrap it in a lambda)", 36);
            }
            return;
        }
        load_symbol(c, e->symbol, e->span);
        return;
    }
    case PLUM_EXPR_UNARY:
        if (e->as.unary.op != PLUM_TOK_NOT && untyped(c, e->as.unary.operand->ty, e->span)) {
            return;
        }
        compile_expr(c, e->as.unary.operand);
        if (e->as.unary.op == PLUM_TOK_MINUS && object_decl(e->as.unary.operand->ty) != NULL) {
            op2(c, PLUM_OP_INVOKE, method_id(c, "negate"), 0, line); /* -v is v.negate() */
            return;
        }
        switch (e->as.unary.op) {
        case PLUM_TOK_MINUS:
            op(c, ty_is(e->ty, PLUM_TY_FLOAT) ? PLUM_OP_NEG_FLOAT : PLUM_OP_NEG_INT, line);
            break;
        case PLUM_TOK_TILDE:
            op(c, PLUM_OP_BNOT, line);
            break;
        default:
            op(c, PLUM_OP_NOT, line);
            break;
        }
        return;
    case PLUM_EXPR_BINARY:
        compile_binary(c, e);
        return;
    case PLUM_EXPR_AS:
        compile_expr(c, e->as.cast.value);
        if (int_like(e->as.cast.value->ty) && ty_is(e->ty, PLUM_TY_FLOAT)) {
            op(c, PLUM_OP_INT_TO_FLOAT, line);
        } else if (ty_is(e->as.cast.value->ty, PLUM_TY_FLOAT) && int_like(e->ty)) {
            op2(c, PLUM_OP_CALL_BUILTIN, PLUM_BUILTIN_INT, 1, line);
        }
        return;
    case PLUM_EXPR_CALL:
        compile_call(c, e);
        return;
    case PLUM_EXPR_IF: {
        Jumps to_else = {0};
        compile_cond(c, e->as.if_.cond, &to_else);
        compile_as(c, e->as.if_.then, e->ty);
        size_t to_end = emit_jump(c, PLUM_OP_JUMP, line);
        patch_jumps(c, &to_else, e->span);
        compile_as(c, e->as.if_.otherwise, e->ty);
        patch_jump(c, to_end, e->span);
        return;
    }
    case PLUM_EXPR_FIELD:
        compile_field(c, e);
        return;
    case PLUM_EXPR_IS: {
        const PlumType *ty = e->as.cast.type;
        PlumSymbol *tree = ty->kind == PLUM_TYPE_NAME ? ty->as.name.symbol : NULL;
        const PlumTy *vt = e->as.cast.value->ty;
        if (vt != NULL && vt->kind == PLUM_TY_OPTIONAL &&
            (tree == NULL || (tree->kind != PLUM_SYM_TREE && tree->kind != PLUM_SYM_TRAIT))) {
            /* x is none, x is T for an optional x: the checker allowed only those */
            bool none = tree != NULL && tree->kind == PLUM_SYM_BUILTIN_TYPE &&
                        strcmp(tree->name, "none") == 0;
            compile_expr(c, e->as.cast.value);
            op(c, PLUM_OP_IS_NONE, line);
            if (!none) {
                op(c, PLUM_OP_NOT, line);
            }
            return;
        }
        if (tree != NULL && tree->kind == PLUM_SYM_TRAIT) {
            compile_expr(c, e->as.cast.value);
            uint16_t k = constant(
                c, plum_obj(&plum_string_new(tree->name, strlen(tree->name))->obj), e->span);
            op1(c, PLUM_OP_IS_TRAIT, k, line);
            return;
        }
        if (tree == NULL || tree->kind != PLUM_SYM_TREE) {
            unsupported(c, e->span, "'is' with this type", 36);
            return;
        }
        compile_expr(c, e->as.cast.value);
        op1(c, PLUM_OP_IS_TREE, tree_constant(c, tree, e->span), line);
        return;
    }
    case PLUM_EXPR_SELF:
    case PLUM_EXPR_SUPER:
        load_symbol(c, e->symbol, e->span); /* super alone is self, seen as the parent */
        return;
    case PLUM_EXPR_LIST:
        compile_list(c, e);
        return;
    case PLUM_EXPR_INDEX:
        compile_index(c, e);
        return;
    case PLUM_EXPR_MAP:
        compile_map(c, e);
        return;
    case PLUM_EXPR_TUPLE:
        compile_tuple(c, e, e->ty);
        return;
    case PLUM_EXPR_RANGE:
        return; /* not a value: the checker allows it only where it is used */
    case PLUM_EXPR_LAMBDA:
        compile_lambda(c, e);
        return;
    case PLUM_EXPR_MATCH:
        compile_match(c, e);
        return;
    case PLUM_EXPR_TRY: {
        /* try expr: the value, or none if computing it throws */
        size_t to_none = emit_jump(c, PLUM_OP_TRY, line);
        compile_expr(c, e->as.inner);
        op1(c, PLUM_OP_END_TRY, 1, line);
        size_t to_end = emit_jump(c, PLUM_OP_JUMP, line);
        patch_jump(c, to_none, e->span);
        op(c, PLUM_OP_POP, line); /* the error */
        op(c, PLUM_OP_NONE, line);
        patch_jump(c, to_end, e->span);
        return;
    }
    case PLUM_EXPR_SPAWN:
        compile_spawn(c, e);
        return;
    case PLUM_EXPR_THROW:
        /* Never gives a value: what follows it doesn't run. */
        compile_expr(c, e->as.inner);
        op(c, PLUM_OP_THROW, line);
        return;
    case PLUM_EXPR_WILDCARD:
    case PLUM_EXPR_ERROR:
        return;
    }
}

/* ------------------------------------------------------------------ */
/* Statements                                                          */
/* ------------------------------------------------------------------ */

static void compile_block(Compiler *c, const PlumStmt *block) {
    int saved = c->fs->next_slot; /* slots of the block's variables are reused after it */
    if (block->kind == PLUM_STMT_BLOCK) {
        for (size_t i = 0; i < block->as.block.count; i++) {
            compile_stmt(c, block->as.block.stmts[i]);
        }
    } else {
        compile_stmt(c, block);
    }
    c->fs->next_slot = saved;
}

/* ------------------------------------------------------------------ */
/* Errors                                                              */
/* ------------------------------------------------------------------ */

/*
 * Leaving tries early (return, break, continue): end each try's handlers,
 * then run its finally, innermost first, down to `until`. The handlers end
 * first so an error in a finally isn't caught by its own try.
 */
static void leave_tries(Compiler *c, Try *until, uint32_t line) {
    Try *saved = c->fs->tries;
    for (Try *t = saved; t != until && t != NULL; t = t->outer) {
        if (t->handlers > 0) {
            op1(c, PLUM_OP_END_TRY, (uint16_t)t->handlers, line);
        }
        if (t->finally != NULL) {
            c->fs->tries = t->outer; /* code in the finally is outside this try */
            compile_block(c, t->finally);
        }
    }
    c->fs->tries = saved;
}

/*
 * try { body } catch e: A { } catch e { } finally { }
 *
 *       TRY to_finally          (with a finally)
 *       TRY to_catches          (with catches)
 *       body
 *       END_TRY 1
 *       JUMP after
 *   to_catches:                 the error is on the stack
 *       DUP, IS_TREE A, JUMP_IF_FALSE next ; SET_LOCAL e ; catch body ; JUMP after
 *   next: ... a plain catch takes anything ...
 *       THROW                   no catch matched: on to the next try out
 *   after:
 *       END_TRY 1               (with a finally)
 *       finally
 *       JUMP end
 *   to_finally:                 an error got past the catches
 *       SET_LOCAL hidden ; finally ; GET_LOCAL hidden ; THROW
 *   end:
 */
static void compile_try(Compiler *c, const PlumStmt *s) {
    uint32_t line = s->span.line;
    const PlumStmt *finally = s->as.try_.finally;
    size_t catches = s->as.try_.catch_count;
    Try t = {c->fs->tries, 0, finally};
    c->fs->tries = &t;

    size_t to_finally = 0, to_catches = 0;
    if (finally != NULL) {
        to_finally = emit_jump(c, PLUM_OP_TRY, line);
        t.handlers++;
    }
    if (catches > 0) {
        to_catches = emit_jump(c, PLUM_OP_TRY, line);
        t.handlers++;
    }
    compile_block(c, s->as.try_.body);

    PLUM_ARRAY(size_t) after = {0};
    if (catches > 0) {
        op1(c, PLUM_OP_END_TRY, 1, line);
        t.handlers--; /* the catches run outside their own try */
        plum_array_push(&after, emit_jump(c, PLUM_OP_JUMP, line));
        patch_jump(c, to_catches, s->span);
        bool caught_all = false;
        for (size_t i = 0; i < catches && !caught_all; i++) {
            const PlumCatch *cat = &s->as.try_.catches[i];
            uint32_t at = cat->span.line;
            size_t next = 0;
            PlumSymbol *tree = cat->type != NULL && cat->type->kind == PLUM_TYPE_NAME
                                   ? cat->type->as.name.symbol
                                   : NULL;
            bool test =
                tree != NULL && !(is_builtin_error(tree) && strcmp(tree->name, "Error") == 0);
            if (test) {
                op(c, PLUM_OP_DUP, at);
                op1(c, PLUM_OP_IS_TREE, tree_constant(c, tree, cat->span), at);
                next = emit_jump(c, PLUM_OP_JUMP_IF_FALSE, at);
            } else {
                caught_all = true; /* the catches after this one can't be reached */
            }
            int saved = c->fs->next_slot;
            uint16_t slot = new_local(c, cat->symbol, cat->span);
            op1(c, PLUM_OP_SET_LOCAL, slot, at);
            box_if_captured(c, cat->symbol, cat->span);
            compile_block(c, cat->body);
            c->fs->next_slot = saved;
            plum_array_push(&after, emit_jump(c, PLUM_OP_JUMP, at));
            if (test) {
                patch_jump(c, next, cat->span);
            }
        }
        if (!caught_all) {
            op(c, PLUM_OP_THROW, line); /* not one of ours */
        }
    }
    for (size_t i = 0; i < after.len; i++) {
        patch_jump(c, after.items[i], s->span);
    }
    plum_array_free(&after);
    c->fs->tries = t.outer;

    if (finally != NULL) {
        op1(c, PLUM_OP_END_TRY, 1, line);
        compile_block(c, finally);
        size_t to_end = emit_jump(c, PLUM_OP_JUMP, line);
        patch_jump(c, to_finally, s->span);
        int saved = c->fs->next_slot;
        uint16_t hidden = new_local(c, NULL, s->span);
        op1(c, PLUM_OP_SET_LOCAL, hidden, line);
        compile_block(c, finally);
        op1(c, PLUM_OP_GET_LOCAL, hidden, line);
        op(c, PLUM_OP_THROW, line); /* on its way out, first place kept */
        c->fs->next_slot = saved;
        patch_jump(c, to_end, s->span);
    }
}

static void begin_loop(Compiler *c, Loop *loop, bool is_for) {
    memset(loop, 0, sizeof *loop);
    loop->outer = c->fs->loop;
    loop->is_for = is_for;
    loop->start = chunk(c)->code.len;
    loop->tries = c->fs->tries;
    c->fs->loop = loop;
}

static void patch_all(Compiler *c, size_t *at, size_t n, PlumSpan span) {
    for (size_t i = 0; i < n; i++) {
        patch_jump(c, at[i], span);
    }
}

static void end_loop(Compiler *c, Loop *loop, PlumSpan span) {
    patch_all(c, loop->breaks.items, loop->breaks.len, span);
    plum_array_free(&loop->breaks);
    plum_array_free(&loop->continues);
    c->fs->loop = loop->outer;
}

/*
 * Is `e` an int local compared with a literal from -32768 to 32767, which
 * compile_cond does with one JUMP_IF_NOT_*_INT_LK? Its row (== != < <= >
 * >=) in *row.
 */
static bool local_literal_comparison(Compiler *c, const PlumExpr *e, int *row) {
    uint16_t slot;
    if (number_comparison(e) != 0 || e->as.binary.right->kind != PLUM_EXPR_INT ||
        e->as.binary.right->as.i < INT16_MIN || e->as.binary.right->as.i > INT16_MAX ||
        !plain_local(c, e->as.binary.left, &slot)) {
        return false;
    }
    PlumTokenKind tok = e->as.binary.op;
    *row = tok == PLUM_TOK_EQ_EQ     ? 0
           : tok == PLUM_TOK_BANG_EQ ? 1
           : tok == PLUM_TOK_LESS    ? 2
           : tok == PLUM_TOK_LESS_EQ ? 3
           : tok == PLUM_TOK_GREATER ? 4
                                     : 5;
    return true;
}

/*
 * while x < k { body } with an int local and a literal tests the
 * condition again at the bottom (#123):
 *
 *   start: JUMP_IF_NOT_LT_INT_LK x k -> exit   (continue goes back here)
 *   body:  ...
 *          LOOP_IF_LT_INT_LK x k -> body       (a step, as LOOP)
 *   exit:
 *
 * one instruction each time round instead of LOOP and the test.
 */
static void compile_while(Compiler *c, const PlumStmt *s) {
    Loop loop;
    begin_loop(c, &loop, false);
    Jumps exit = {0};
    int row;
    if (s->as.while_.name != NULL) {
        /* while plant x = value: each time round, x holds the value; stop
         * when it is none */
        int saved = c->fs->next_slot;
        uint32_t line = s->span.line;
        compile_expr(c, s->as.while_.value);
        uint16_t slot = new_local(c, s->symbol, s->span);
        op1(c, PLUM_OP_SET_LOCAL, slot, line);
        op1(c, PLUM_OP_GET_LOCAL, slot, line);
        op(c, PLUM_OP_IS_NONE, line);
        op(c, PLUM_OP_NOT, line);
        plum_array_push(&exit, emit_jump(c, PLUM_OP_JUMP_IF_FALSE, line));
        box_if_captured(c, s->symbol, s->span);
        compile_block(c, s->as.while_.body);
        emit_loop(c, loop.start, s->span);
        patch_jumps(c, &exit, s->span);
        end_loop(c, &loop, s->span);
        c->fs->next_slot = saved;
        return;
    }
    if (local_literal_comparison(c, s->as.while_.cond, &row)) {
        static const PlumOpcode back[6] = {
            PLUM_OP_LOOP_IF_EQ_INT_LK, PLUM_OP_LOOP_IF_NE_INT_LK, PLUM_OP_LOOP_IF_LT_INT_LK,
            PLUM_OP_LOOP_IF_LE_INT_LK, PLUM_OP_LOOP_IF_GT_INT_LK, PLUM_OP_LOOP_IF_GE_INT_LK,
        };
        const PlumExpr *cond = s->as.while_.cond;
        uint16_t slot;
        plain_local(c, cond->as.binary.left, &slot);
        compile_cond(c, cond, &exit);
        size_t body = chunk(c)->code.len;
        compile_block(c, s->as.while_.body);
        size_t distance = chunk(c)->code.len + 7 - body;
        if (distance > 0xFFFF) {
            plum_diag_error(c->diags, s->span, "E0602",
                            "this loop is too long; split it into functions");
            distance = 0;
        }
        op2(c, back[row], slot, (uint16_t)(int16_t)cond->as.binary.right->as.i, s->span.line);
        plum_chunk_write_u16(chunk(c), (uint16_t)distance, s->span.line);
        patch_jumps(c, &exit, s->span);
        end_loop(c, &loop, s->span);
        return;
    }
    compile_cond(c, s->as.while_.cond, &exit);
    compile_block(c, s->as.while_.body);
    emit_loop(c, loop.start, s->span);
    patch_jumps(c, &exit, s->span);
    end_loop(c, &loop, s->span);
}

/*
 * for x in items / for i, x in items.enumerate(): the list (a snapshot,
 * since lists are values) and a position live in hidden slots; FOR_EACH
 * puts the next item in the loop variable or leaves the loop.
 */
/*
 * for x in channel: receive until the channel is closed and empty.
 *
 *   start: GET ch; receive; JUMP_IF_NONE_KEEP done; SET x; body; LOOP start
 *   done:  POP (the none)
 *   end:   (break lands here)
 */
/* `for (k, v) in`, `for i, (a, b) in`: take the item in `var` (and the
 * second one in var + 1) apart into the pattern's names, each time round. */
static void unpack_loop_names(Compiler *c, const PlumStmt *s, uint16_t var) {
    const PlumExpr *patterns[2] = {s->as.for_.first_pattern, s->as.for_.second_pattern};
    for (int i = 0; i < 2; i++) {
        if (patterns[i] != NULL) {
            op1(c, PLUM_OP_GET_LOCAL, (uint16_t)(var + i), patterns[i]->span.line);
            store_tuple(c, patterns[i], true);
        }
    }
}

static void compile_for_channel(Compiler *c, const PlumStmt *s) {
    uint32_t line = s->span.line;
    int saved = c->fs->next_slot;
    uint16_t ch = new_local(c, NULL, s->span);
    uint16_t var = new_local(c, s->symbol, s->span);
    compile_expr(c, s->as.for_.iterable);
    op1(c, PLUM_OP_SET_LOCAL, ch, line);
    Loop loop;
    begin_loop(c, &loop, false); /* continue goes back to receive */
    op1(c, PLUM_OP_GET_LOCAL, ch, line);
    op2(c, PLUM_OP_CALL_NATIVE,
        (uint16_t)plum_native_id(plum_native_function(&plum_module_tasks, "receive")), 1, line);
    size_t done = emit_jump(c, PLUM_OP_JUMP_IF_NONE_KEEP, line);
    op1(c, PLUM_OP_SET_LOCAL, var, line);
    box_if_captured(c, s->symbol, s->span);
    unpack_loop_names(c, s, var);
    compile_block(c, s->as.for_.body);
    emit_loop(c, loop.start, s->span);
    patch_jump(c, done, s->span);
    op(c, PLUM_OP_POP, line);
    end_loop(c, &loop, s->span);
    c->fs->next_slot = saved;
}

static void compile_for_each(Compiler *c, const PlumStmt *s) {
    const PlumExpr *it = s->as.for_.iterable;
    if (ty_is(it->ty, PLUM_TY_CHANNEL)) {
        compile_for_channel(c, s);
        return;
    }
    bool enumerate = it->kind == PLUM_EXPR_CALL && it->as.call.callee->kind == PLUM_EXPR_FIELD &&
                     strcmp(it->as.call.callee->as.field.name, "enumerate") == 0;
    const PlumExpr *source = enumerate ? it->as.call.callee->as.field.object : it;
    if (!ty_is(source->ty, PLUM_TY_LIST) && !ty_is(source->ty, PLUM_TY_MAP) &&
        !ty_is(source->ty, PLUM_TY_SET) && !ty_is(source->ty, PLUM_TY_STR) &&
        !ty_is(source->ty, PLUM_TY_COUNTER) && !read_as_list(source->ty)) {
        unsupported(c, it->span, "loops over this", 36);
        return;
    }
    bool two = enumerate || s->as.for_.second != NULL ||
               s->as.for_.second_pattern != NULL; /* i, x or key, value */
    uint32_t line = s->span.line;
    int saved = c->fs->next_slot;
    uint16_t list = new_local(c, NULL, s->span);
    new_slot(c, NULL, s->span, SLOT_NUMBER); /* list + 1: the position */
    uint16_t var = new_local(c, s->symbol, s->span);
    if (two) {
        new_local(c, s->symbol2, s->span); /* var + 1: the item, or the value */
    }
    compile_expr(c, source);
    if (read_as_list(source->ty)) {
        emit_as_list(c, source->ty, line); /* a deque front to back, a heap as it pops */
    }
    op1(c, PLUM_OP_SET_LOCAL, list, line);
    emit_const(c, plum_int(0), s->span);
    op1(c, PLUM_OP_SET_LOCAL, (uint16_t)(list + 1), line);

    Loop loop;
    begin_loop(c, &loop, false); /* continue goes back to FOR_EACH */
    op2(c, two ? PLUM_OP_FOR_EACH2 : PLUM_OP_FOR_EACH, list, var, line);
    plum_chunk_write_u16(chunk(c), 0xFFFF, line);
    size_t exit_at = chunk(c)->code.len - 2;
    box_if_captured(c, s->symbol, s->span); /* a fresh cell each time round */
    if (two) {
        box_if_captured(c, s->symbol2, s->span);
    }
    unpack_loop_names(c, s, var);
    compile_block(c, s->as.for_.body);
    emit_loop(c, loop.start, s->span);
    patch_jump(c, exit_at, s->span);
    end_loop(c, &loop, s->span);
    c->fs->next_slot = saved;
}

/*
 * for i in a..b: i and a hidden end live in neighbouring slots.
 *
 *     i = a; end = b
 *     FOR_RANGE i  -> exit when i is already past end
 *   body:
 *     ...
 *   step: FOR_NEXT i  -> i + 1, back to body while it is within end
 *   exit:
 *
 * With a step, `for i in a..b step s`, the step takes a third slot and
 * FOR_STEP / FOR_STEP_NEXT do the same, in either direction; a plain range
 * keeps the two instructions above, the fast path.
 */
static void compile_for(Compiler *c, const PlumStmt *s) {
    const PlumExpr *it = s->as.for_.iterable;
    if (it->kind != PLUM_EXPR_RANGE) {
        compile_for_each(c, s);
        return;
    }
    uint32_t line = s->span.line;
    int saved = c->fs->next_slot;
    /* A captured loop variable gets a fresh cell each time round, so the
     * loop counts in a hidden slot and copies the count into it. */
    bool boxed = s->symbol != NULL && s->symbol->captured;
    uint16_t var = new_local(c, boxed ? NULL : s->symbol, s->span); /* `for _ in`: no symbol */
    new_slot(c, NULL, s->span, SLOT_NUMBER);                        /* var + 1: the end */
    const PlumExpr *by = it->as.range.step;
    if (by != NULL) {
        new_slot(c, NULL, s->span, SLOT_NUMBER); /* var + 2: the step */
    }
    uint16_t user = boxed ? new_local(c, s->symbol, s->span) : var;
    bool inclusive = it->as.range.inclusive;

    compile_expr(c, it->as.range.low);
    op1(c, PLUM_OP_SET_LOCAL, var, line);
    compile_expr(c, it->as.range.high);
    op1(c, PLUM_OP_SET_LOCAL, (uint16_t)(var + 1), line);
    if (by != NULL) {
        compile_expr(c, by);
        op1(c, PLUM_OP_SET_LOCAL, (uint16_t)(var + 2), line);
    }

    Loop loop;
    begin_loop(c, &loop, true);
    op2(c, by != NULL ? PLUM_OP_FOR_STEP : PLUM_OP_FOR_RANGE, var, inclusive, line);
    plum_chunk_write_u16(chunk(c), 0xFFFF, line);
    size_t exit_at = chunk(c)->code.len - 2;
    size_t body = chunk(c)->code.len; /* FOR_NEXT checks the range itself */
    if (boxed) {
        op1(c, PLUM_OP_GET_LOCAL, var, line);
        op1(c, PLUM_OP_SET_LOCAL, user, line);
        op1(c, PLUM_OP_BOX_LOCAL, user, line);
    }

    compile_block(c, s->as.for_.body);

    patch_all(c, loop.continues.items, loop.continues.len, s->span);
    op2(c, by != NULL ? PLUM_OP_FOR_STEP_NEXT : PLUM_OP_FOR_NEXT, var, inclusive, line);
    size_t back = chunk(c)->code.len + 2 - body;
    plum_chunk_write_u16(chunk(c), (uint16_t)(back <= 0xFFFF ? back : 0), line);
    if (back > 0xFFFF) {
        plum_diag_error(c->diags, s->span, "E0602",
                        "this loop is too long; split it into functions");
    }
    patch_jump(c, exit_at, s->span);
    end_loop(c, &loop, s->span);
    c->fs->next_slot = saved;
}

static PlumTokenKind compound_operator(PlumTokenKind tok);

/*
 * obj.f = v and obj.f op= v with obj in a local: the local names the
 * object, so nothing is copied out. obj.f += k and obj.f -= k on an int
 * or float field, with k a literal or a local, is one instruction that
 * changes the field in place (FIELD_ADD_INT_K, FIELD_SUB_FLOAT_L, ...).
 */
static void compile_local_field_assign(Compiler *c, const PlumStmt *s, uint16_t slot, int index,
                                       bool weak) {
    const PlumExpr *target = s->as.assign.target;
    const PlumExpr *value = s->as.assign.value;
    uint32_t line = s->span.line;
    if (s->as.assign.op == PLUM_TOK_EQ) {
        compile_as(c, value, target->ty);
    } else {
        PlumTokenKind tok = compound_operator(s->as.assign.op);
        bool fl = ty_is(target->ty, PLUM_TY_FLOAT);
        uint16_t from;
        if (!weak && (tok == PLUM_TOK_PLUS || tok == PLUM_TOK_MINUS) &&
            (fl || ty_is(target->ty, PLUM_TY_INT))) {
            bool plus = tok == PLUM_TOK_PLUS;
            PlumOpcode o = PLUM_OPCODE_COUNT;
            uint16_t operand = 0;
            if (value->kind == PLUM_EXPR_INT) {
                o = fl ? (plus ? PLUM_OP_FIELD_ADD_FLOAT_K : PLUM_OP_FIELD_SUB_FLOAT_K)
                       : (plus ? PLUM_OP_FIELD_ADD_INT_K : PLUM_OP_FIELD_SUB_INT_K);
                operand = constant(c, fl ? plum_float((double)value->as.i) : plum_int(value->as.i),
                                   value->span);
            } else if (fl && value->kind == PLUM_EXPR_FLOAT) {
                o = plus ? PLUM_OP_FIELD_ADD_FLOAT_K : PLUM_OP_FIELD_SUB_FLOAT_K;
                operand = constant(c, plum_float(value->as.f), value->span);
            } else if (plain_local(c, value, &from) &&
                       (fl ? ty_is(value->ty, PLUM_TY_FLOAT) : ty_is(value->ty, PLUM_TY_INT))) {
                o = fl ? (plus ? PLUM_OP_FIELD_ADD_FLOAT_L : PLUM_OP_FIELD_SUB_FLOAT_L)
                       : (plus ? PLUM_OP_FIELD_ADD_INT_L : PLUM_OP_FIELD_SUB_INT_L);
                operand = from;
            }
            if (o != PLUM_OPCODE_COUNT) {
                op2(c, o, slot, (uint16_t)index, line);
                plum_chunk_write_u16(chunk(c), operand, line);
                return;
            }
        }
        op2(c, PLUM_OP_GET_FIELD_L, slot, (uint16_t)index, line);
        arithmetic(c, tok, NULL, target->ty, value, line);
    }
    if (weak) {
        op(c, PLUM_OP_WEAK, line);
    }
    op2(c, PLUM_OP_SET_FIELD_L, slot, (uint16_t)index, line);
}

/*
 * obj.f = v and obj.f op= v. Objects are shared, so SET_FIELD changes the
 * one object every holder sees. The object is computed once.
 */
static void compile_field_assign(Compiler *c, const PlumStmt *s) {
    const PlumExpr *target = s->as.assign.target;
    PlumSymbol *tree = tree_of(target->as.field.object->ty);
    int index = tree != NULL ? field_index(tree, target->as.field.name) : -1;
    if (index < 0 || target->as.field.optional) {
        unsupported(c, target->span, "assigning to this field", 36);
        return;
    }
    uint32_t line = s->span.line;
    uint16_t slot;
    if (object_local(c, target->as.field.object, &slot)) {
        compile_local_field_assign(c, s, slot, index, field_weak(tree, index));
        return;
    }
    int saved = c->fs->next_slot;
    uint16_t obj = new_local(c, NULL, s->span);
    compile_expr(c, target->as.field.object);
    op1(c, PLUM_OP_SET_LOCAL, obj, line);
    op1(c, PLUM_OP_GET_LOCAL, obj, line);
    if (s->as.assign.op == PLUM_TOK_EQ) {
        compile_as(c, s->as.assign.value, target->ty);
    } else {
        op1(c, PLUM_OP_GET_LOCAL, obj, line);
        op1(c, PLUM_OP_GET_FIELD, (uint16_t)index, line);
        arithmetic(c, compound_operator(s->as.assign.op), NULL, target->ty, s->as.assign.value,
                   line);
    }
    if (field_weak(tree, index)) {
        op(c, PLUM_OP_WEAK, line);
    }
    op1(c, PLUM_OP_SET_FIELD, (uint16_t)index, line);
    c->fs->next_slot = saved;
}

/*
 * grid[i][j] = v and grid[i][j] op= v: each key is computed once into a
 * hidden slot; SET_PATH takes the keys and the new value.
 */
static void compile_path_assign(Compiler *c, const PlumStmt *s) {
    const PlumExpr *target = s->as.assign.target;
    const PlumExpr *keys[MAX_PATH];
    int depth = 0;
    PlumSymbol *base = path_of(c, target, keys, &depth);
    int field = 0;
    const PlumExpr *object = base == NULL ? field_path(target, keys, &depth, &field) : NULL;
    if (base == NULL && object == NULL) {
        unsupported(c, target->span, "assigning into this", 36);
        return;
    }
    uint32_t line = s->span.line;
    int saved = c->fs->next_slot;
    uint16_t obj = 0;
    if (object != NULL) {
        /* obj.field[k] = v: the object once, under the keys */
        obj = new_local(c, NULL, s->span);
        compile_object(c, object);
        op1(c, PLUM_OP_SET_LOCAL, obj, line);
    }
    uint16_t first = 0;
    for (int i = 0; i < depth; i++) {
        uint16_t slot = new_local(c, NULL, s->span);
        if (i == 0) {
            first = slot;
        }
        compile_key(c, keys[i]);
        op1(c, PLUM_OP_SET_LOCAL, slot, line);
    }
    if (object != NULL) {
        op1(c, PLUM_OP_GET_LOCAL, obj, line);
    }
    for (int i = 0; i < depth; i++) {
        op1(c, PLUM_OP_GET_LOCAL, (uint16_t)(first + i), line);
    }
    if (s->as.assign.op == PLUM_TOK_EQ) {
        compile_as(c, s->as.assign.value, target->ty);
    } else {
        /* the old value: down the same keys */
        if (object != NULL) {
            op1(c, PLUM_OP_GET_LOCAL, obj, line);
            op1(c, PLUM_OP_GET_FIELD, (uint16_t)field, line);
        } else {
            load_symbol(c, base, s->span);
        }
        for (int i = 0; i < depth; i++) {
            op1(c, PLUM_OP_GET_LOCAL, (uint16_t)(first + i), line);
            op(c,
               ty_is(keys[i]->as.index.object->ty, PLUM_TY_MAP) ? PLUM_OP_INDEX_MAP
                                                                : PLUM_OP_INDEX_LIST,
               line);
        }
        arithmetic(c, compound_operator(s->as.assign.op), NULL, target->ty, s->as.assign.value,
                   line);
    }
    if (object != NULL) {
        op2(c, PLUM_OP_SET_PATH_FIELD, (uint16_t)field, (uint16_t)depth, line);
        c->fs->next_slot = saved;
        return;
    }
    uint16_t n;
    PlumOpcode o = place_op(c, base, PLUM_OP_SET_PATH_LOCAL, PLUM_OP_SET_PATH_GLOBAL,
                            PLUM_OP_SET_PATH_CAPTURE, &n);
    op2(c, o, n, (uint16_t)depth, line);
    c->fs->next_slot = saved;
}

/*
 * xs[i] = v and xs[i] op= v on a list variable. The index is computed once
 * into a hidden slot; SET_INDEX takes the index and the new value.
 */
static void compile_index_assign(Compiler *c, const PlumStmt *s) {
    const PlumExpr *target = s->as.assign.target;
    const PlumExpr *obj = target->as.index.object;
    PlumSymbol *place = place_of(c, obj);
    bool is_map = ty_is(obj->ty, PLUM_TY_MAP);
    if (place == NULL && target->as.index.index->kind != PLUM_EXPR_RANGE) {
        compile_path_assign(c, s);
        return;
    }
    if ((!ty_is(obj->ty, PLUM_TY_LIST) && !is_map) || place == NULL ||
        target->as.index.index->kind == PLUM_EXPR_RANGE) {
        unsupported(c, target->span, "assigning to a slice", 36);
        return;
    }
    uint32_t line = s->span.line;
    int saved = c->fs->next_slot;
    uint16_t idx = new_local(c, NULL, s->span);
    if (is_map) {
        compile_as(c, target->as.index.index, obj->ty->as.map.key);
    } else {
        compile_expr(c, target->as.index.index);
    }
    op1(c, PLUM_OP_SET_LOCAL, idx, line);
    op1(c, PLUM_OP_GET_LOCAL, idx, line);
    if (s->as.assign.op == PLUM_TOK_EQ) {
        compile_as(c, s->as.assign.value, target->ty);
    } else {
        load_symbol(c, place, obj->span);
        op1(c, PLUM_OP_GET_LOCAL, idx, line);
        op(c, is_map ? PLUM_OP_INDEX_MAP : PLUM_OP_INDEX_LIST, line);
        arithmetic(c, compound_operator(s->as.assign.op), NULL, target->ty, s->as.assign.value,
                   line);
    }
    uint16_t n;
    PlumOpcode o = place_op(c, place, PLUM_OP_SET_INDEX_LOCAL, PLUM_OP_SET_INDEX_GLOBAL,
                            PLUM_OP_SET_INDEX_CAPTURE, &n);
    op1(c, o, n, line);
    c->fs->next_slot = saved;
}

static PlumTokenKind compound_operator(PlumTokenKind tok) {
    static const struct {
        PlumTokenKind assign, bin;
    } ops[] = {
        {PLUM_TOK_PLUS_EQ, PLUM_TOK_PLUS},
        {PLUM_TOK_MINUS_EQ, PLUM_TOK_MINUS},
        {PLUM_TOK_STAR_EQ, PLUM_TOK_STAR},
        {PLUM_TOK_SLASH_EQ, PLUM_TOK_SLASH},
        {PLUM_TOK_SLASH_SLASH_EQ, PLUM_TOK_SLASH_SLASH},
        {PLUM_TOK_PERCENT_EQ, PLUM_TOK_PERCENT},
        {PLUM_TOK_STAR_STAR_EQ, PLUM_TOK_STAR_STAR},
        {PLUM_TOK_AMP_EQ, PLUM_TOK_AMP},
        {PLUM_TOK_PIPE_EQ, PLUM_TOK_PIPE},
        {PLUM_TOK_CARET_EQ, PLUM_TOK_CARET},
        {PLUM_TOK_LESS_LESS_EQ, PLUM_TOK_LESS_LESS},
        {PLUM_TOK_GREATER_GREATER_EQ, PLUM_TOK_GREATER_GREATER},
    };
    for (size_t i = 0; i < sizeof ops / sizeof ops[0]; i++) {
        if (ops[i].assign == tok) {
            return ops[i].bin;
        }
    }
    return PLUM_TOK_PLUS;
}

/*
 * x op= v, and x = x op v, on an int local x, with v an int literal or an
 * int local: one instruction changes x in place (LOCAL_ADD_INT_K, ...).
 * The same for += and -= on an int global (GLOBAL_ADD_INT_K, ...).
 * Emits it and returns true, or emits nothing and returns false.
 */
static bool local_update(Compiler *c, const PlumExpr *target, PlumTokenKind tok,
                         const PlumExpr *right, uint32_t line) {
    static const struct {
        PlumTokenKind tok;
        PlumOpcode k, l;
    } ops[] = {
        {PLUM_TOK_PLUS, PLUM_OP_LOCAL_ADD_INT_K, PLUM_OP_LOCAL_ADD_INT_L},
        {PLUM_TOK_MINUS, PLUM_OP_LOCAL_SUB_INT_K, PLUM_OP_LOCAL_SUB_INT_L},
        {PLUM_TOK_STAR, PLUM_OP_LOCAL_MUL_INT_K, PLUM_OPCODE_COUNT},
        {PLUM_TOK_SLASH_SLASH, PLUM_OP_LOCAL_FLOORDIV_INT_K, PLUM_OPCODE_COUNT},
        {PLUM_TOK_PERCENT, PLUM_OP_LOCAL_MOD_INT_K, PLUM_OPCODE_COUNT},
    };
    /* an int global: += and -= only */
    static const PlumOpcode global_ops[2][2] = {
        {PLUM_OP_GLOBAL_ADD_INT_K, PLUM_OP_GLOBAL_ADD_INT_L},
        {PLUM_OP_GLOBAL_SUB_INT_K, PLUM_OP_GLOBAL_SUB_INT_L},
    };
    uint16_t slot, from;
    if (!ty_is(target->ty, PLUM_TY_INT) || !int_like(right->ty)) {
        return false;
    }
    if (!plain_local(c, target, &slot)) {
        const PlumSymbol *sym = target->symbol;
        int row = tok == PLUM_TOK_PLUS ? 0 : tok == PLUM_TOK_MINUS ? 1 : -1;
        if (row < 0 || sym == NULL || !sym->global || !sym->has_slot) {
            return false;
        }
        slot = (uint16_t)sym->slot;
        if (right->kind == PLUM_EXPR_INT) {
            op2(c, global_ops[row][0], slot, constant(c, plum_int(right->as.i), right->span), line);
            return true;
        }
        if (plain_local(c, right, &from)) {
            op2(c, global_ops[row][1], slot, from, line);
            return true;
        }
        return false;
    }
    for (size_t i = 0; i < sizeof ops / sizeof ops[0]; i++) {
        if (ops[i].tok != tok) {
            continue;
        }
        if (right->kind == PLUM_EXPR_INT &&
            (i < 3 || right->as.i > 0)) { /* // and % by more than 0 can't fail */
            op2(c, ops[i].k, slot, constant(c, plum_int(right->as.i), right->span), line);
            return true;
        }
        if (ops[i].l != PLUM_OPCODE_COUNT && plain_local(c, right, &from)) {
            op2(c, ops[i].l, slot, from, line);
            return true;
        }
        return false;
    }
    return false;
}

/*
 * x += v, x -= v, x = x + v and x = x - v on an int local x, with any int
 * v: v is pushed and LOCAL_ADD_INT (LOCAL_SUB_INT) adds it to x in place,
 * instead of GET_LOCAL x, v, ADD_INT, SET_LOCAL x (#123). Only the running
 * function can assign to x, so reading it after computing v gives the
 * same value. Emits it and returns true, or emits nothing and returns
 * false.
 */
static bool local_add_popped(Compiler *c, const PlumStmt *s) {
    const PlumExpr *target = s->as.assign.target, *value = s->as.assign.value;
    PlumTokenKind tok = s->as.assign.op;
    const PlumExpr *v = NULL;
    PlumTokenKind bin = PLUM_TOK_EQ;
    if (tok == PLUM_TOK_PLUS_EQ || tok == PLUM_TOK_MINUS_EQ) {
        v = value;
        bin = compound_operator(tok);
    } else if (tok == PLUM_TOK_EQ && value->kind == PLUM_EXPR_BINARY &&
               (value->as.binary.op == PLUM_TOK_PLUS || value->as.binary.op == PLUM_TOK_MINUS) &&
               value->as.binary.left->kind == PLUM_EXPR_NAME &&
               value->as.binary.left->symbol == target->symbol) {
        v = value->as.binary.right;
        bin = value->as.binary.op;
    }
    uint16_t slot;
    if (v == NULL || !ty_is(target->ty, PLUM_TY_INT) || !int_like(v->ty) ||
        !plain_local(c, target, &slot)) {
        return false;
    }
    compile_expr(c, v);
    op1(c, bin == PLUM_TOK_PLUS ? PLUM_OP_LOCAL_ADD_INT : PLUM_OP_LOCAL_SUB_INT, slot,
        s->span.line);
    return true;
}

static void compile_assign(Compiler *c, const PlumStmt *s) {
    const PlumExpr *target = s->as.assign.target;
    if (target->kind == PLUM_EXPR_INDEX) {
        compile_index_assign(c, s);
        return;
    }
    if (target->kind == PLUM_EXPR_FIELD) {
        compile_field_assign(c, s);
        return;
    }
    if (target->kind == PLUM_EXPR_TUPLE) {
        compile_unpack(c, target, s->as.assign.value, target->ty, false); /* (a, b) = (b, a) */
        return;
    }
    if (target->kind != PLUM_EXPR_NAME) {
        unsupported(c, target->span, "assigning to this", 36);
        return;
    }
    PlumTokenKind tok = s->as.assign.op;
    const PlumExpr *value = s->as.assign.value;
    if (text_append(c, s)) {
        return;
    }
    if (tok != PLUM_TOK_EQ &&
        local_update(c, target, compound_operator(tok), value, s->span.line)) {
        return;
    }
    if (tok == PLUM_TOK_EQ && value->kind == PLUM_EXPR_BINARY &&
        value->as.binary.left->kind == PLUM_EXPR_NAME &&
        value->as.binary.left->symbol == target->symbol && int_like(value->as.binary.left->ty) &&
        local_update(c, target, value->as.binary.op, value->as.binary.right, s->span.line)) {
        return; /* x = x op v */
    }
    if (local_add_popped(c, s)) {
        return;
    }
    if (tok == PLUM_TOK_EQ) {
        compile_as(c, s->as.assign.value, target->ty);
    } else {
        PlumTokenKind bin = compound_operator(tok);
        load_symbol(c, target->symbol, target->span);
        arithmetic(c, bin, NULL, target->ty, s->as.assign.value, s->span.line);
    }
    store_symbol(c, target->symbol, target->span);
}

static void compile_function(Compiler *c, PlumFunction *fn, const PlumBranch *b, int depth,
                             const PlumTy *result, PlumSymbol *self);

static void compile_return(Compiler *c, const PlumExpr *e, uint32_t line);

/* Does a statement of this kind run code of its own on its first line? */
static bool runs_code(PlumStmtKind kind) {
    switch (kind) {
    case PLUM_STMT_BLOCK:
    case PLUM_STMT_TREE:
    case PLUM_STMT_TRAIT:
    case PLUM_STMT_KIND:
    case PLUM_STMT_SEED:
    case PLUM_STMT_ERROR:
        return false;
    default:
        return true;
    }
}

static void compile_stmt(Compiler *c, const PlumStmt *s) {
    uint32_t line = s->span.line;
    if (c->cover_module >= 0 && runs_code(s->kind)) {
        cover(c, line);
    }
    switch (s->kind) {
    case PLUM_STMT_EXPR:
        compile_expr(c, s->as.expr);
        op(c, PLUM_OP_POP, line);
        return;
    case PLUM_STMT_DECL: {
        if (s->as.decl.pattern != NULL) {
            compile_unpack(c, s->as.decl.pattern, s->as.decl.value, s->as.decl.pattern->ty, true);
            return;
        }
        PlumSymbol *sym = s->symbol;
        compile_as(c, s->as.decl.value, sym != NULL ? sym->ty : NULL);
        if (sym != NULL && !sym->global) {
            uint16_t slot = new_local(c, sym, s->span); /* after the value: plant x = x + 1 */
            op1(c, PLUM_OP_SET_LOCAL, slot, line);
            box_if_captured(c, sym, s->span);
        } else if (sym != NULL) {
            store_symbol(c, sym, s->span);
        }
        return;
    }
    case PLUM_STMT_ASSIGN:
        compile_assign(c, s);
        return;
    case PLUM_STMT_BLOCK:
        compile_block(c, s);
        return;
    case PLUM_STMT_IF:
    case PLUM_STMT_IF_PLANT: {
        int saved = c->fs->next_slot;
        Jumps to_else = {0};
        if (s->kind == PLUM_STMT_IF) {
            compile_cond(c, s->as.if_.cond, &to_else);
        } else {
            /* if plant x = value: x holds the value; skip when it is none */
            compile_expr(c, s->as.if_.value);
            uint16_t slot = new_local(c, s->symbol, s->span);
            op1(c, PLUM_OP_SET_LOCAL, slot, line);
            op1(c, PLUM_OP_GET_LOCAL, slot, line);
            op(c, PLUM_OP_IS_NONE, line);
            op(c, PLUM_OP_NOT, line);
            plum_array_push(&to_else, emit_jump(c, PLUM_OP_JUMP_IF_FALSE, line));
            box_if_captured(c, s->symbol, s->span);
        }
        compile_block(c, s->as.if_.then);
        c->fs->next_slot = saved;
        if (s->as.if_.otherwise != NULL) {
            size_t to_end = emit_jump(c, PLUM_OP_JUMP, line);
            patch_jumps(c, &to_else, s->span);
            compile_block(c, s->as.if_.otherwise);
            patch_jump(c, to_end, s->span);
        } else {
            patch_jumps(c, &to_else, s->span);
        }
        return;
    }
    case PLUM_STMT_WHILE:
        compile_while(c, s);
        return;
    case PLUM_STMT_FOR:
        compile_for(c, s);
        return;
    case PLUM_STMT_BREAK:
    case PLUM_STMT_CONTINUE: {
        Loop *loop = c->fs->loop;
        if (loop == NULL) {
            return; /* reported by the flow checks */
        }
        leave_tries(c, loop->tries, line);
        if (s->kind == PLUM_STMT_CONTINUE && !loop->is_for) {
            emit_loop(c, loop->start, s->span);
            return;
        }
        size_t at = emit_jump(c, PLUM_OP_JUMP, line);
        if (s->kind == PLUM_STMT_BREAK) {
            plum_array_push(&loop->breaks, at);
        } else {
            plum_array_push(&loop->continues, at);
        }
        return;
    }
    case PLUM_STMT_RETURN:
        if (s->as.expr == NULL) {
            leave_tries(c, NULL, line);
            op(c, PLUM_OP_RETURN_NONE, line);
        } else {
            compile_return(c, s->as.expr, line);
        }
        return;
    case PLUM_STMT_BRANCH: {
        /* A function inside a function: a local holding a function or
         * closure. If it calls itself, its slot is a cell made first, so
         * the closure can capture it. */
        PlumFunction *fn = plum_function_new(s->as.branch.name, (int)s->as.branch.param_count);
        uint16_t slot = new_local(c, s->symbol, s->span);
        bool boxed = s->symbol != NULL && s->symbol->captured;
        if (boxed) {
            op(c, PLUM_OP_NONE, line);
            op1(c, PLUM_OP_SET_LOCAL, slot, line);
            op1(c, PLUM_OP_BOX_LOCAL, slot, line);
        }
        plum_retain(plum_obj(&fn->obj));
        compile_function(c, fn, &s->as.branch, c->fs->depth + 1,
                         s->symbol != NULL && s->symbol->ty != NULL ? s->symbol->ty->as.func.result
                                                                    : NULL,
                         s->symbol);
        emit_function_value(c, fn, s->span);
        plum_release(plum_obj(&fn->obj));
        op1(c, boxed ? PLUM_OP_SET_CELL : PLUM_OP_SET_LOCAL, slot, line);
        return;
    }
    case PLUM_STMT_THROW:
        compile_expr(c, s->as.expr);
        op(c, PLUM_OP_THROW, line);
        return;
    case PLUM_STMT_TRY:
        compile_try(c, s);
        return;
    case PLUM_STMT_TREE:
    case PLUM_STMT_TRAIT:
    case PLUM_STMT_KIND:
    case PLUM_STMT_SEED:
    case PLUM_STMT_ERROR:
        return; /* declarations: nothing runs */
    }
}

/* Does `e`, the value of a return, end in a call of the function itself:
 * the call, or an arm of an if or match expression that does? */
static bool tail_calls_self(Compiler *c, const PlumExpr *e) {
    switch (e->kind) {
    case PLUM_EXPR_CALL:
        return self_call(c, e);
    case PLUM_EXPR_IF:
        return e->as.if_.otherwise != NULL &&
               (tail_calls_self(c, e->as.if_.then) || tail_calls_self(c, e->as.if_.otherwise));
    case PLUM_EXPR_MATCH:
        if (e->ty == NULL || e->ty->kind == PLUM_TY_NONE) {
            return false;
        }
        for (size_t i = 0; i < e->as.match.arm_count; i++) {
            const PlumStmt *body = e->as.match.arms[i].body;
            if (body->kind == PLUM_STMT_EXPR && tail_calls_self(c, body->as.expr)) {
                return true;
            }
        }
        return false;
    default:
        return false;
    }
}

/*
 * return `e`. Outside a try, a local is returned straight from its slot
 * (RETURN_LOCAL), and a call of the function itself reuses the running
 * frame (TAIL_SELF, spec 6.5): inside a try, the try must still be there
 * while the call runs.
 */
static void compile_return(Compiler *c, const PlumExpr *e, uint32_t line) {
    uint16_t slot;
    if (c->fs->tries == NULL && plain_local(c, e, &slot) && !widens(e->ty, c->result)) {
        op1(c, PLUM_OP_RETURN_LOCAL, slot, line);
        return;
    }
    if (c->fs->tries == NULL && self_call(c, e)) {
        compile_call_as(c, e, true);
        return;
    }
    if (c->fs->tries == NULL && tail_calls_self(c, e)) {
        /* return if c { a } else { b }: each arm is returned (spec 6.5) */
        if (e->kind == PLUM_EXPR_IF) {
            Jumps to_else = {0};
            compile_cond(c, e->as.if_.cond, &to_else);
            compile_return(c, e->as.if_.then, line);
            patch_jumps(c, &to_else, e->span);
            compile_return(c, e->as.if_.otherwise, line);
        } else {
            compile_match_as(c, e, true);
        }
        return;
    }
    compile_as(c, e, c->result);
    leave_tries(c, NULL, line); /* the value waits on the stack */
    PlumChunk *ch = chunk(c);
    if (c->fs->tries == NULL && e->kind == PLUM_EXPR_BINARY && e->as.binary.op == PLUM_TOK_PLUS &&
        c->fs->last_op + 1 == ch->code.len && ch->code.items[c->fs->last_op] == PLUM_OP_ADD_INT) {
        /* return a + b: the sum is returned without being pushed */
        ch->code.items[c->fs->last_op] = PLUM_OP_RETURN_ADD_INT;
        return;
    }
    op(c, PLUM_OP_RETURN, line);
}

typedef PLUM_ARRAY(char) ForeignText;

static void foreign_put(ForeignText *t, const char *s, size_t len) {
    plum_array_reserve(t, len);
    memcpy(t->items + t->len, s, len);
    t->len += len;
}

/*
 * A foreign function's body (docs/ffi.md): plum.ffi's call() with its
 * description (src/stdlib/ffi.c) and the function's arguments. A library
 * written "./x" or "../x" is found from the file that declares it.
 */
static void compile_foreign_body(Compiler *c, const PlumBranch *b, const PlumTy *result) {
    ForeignText t = {0};
    foreign_put(&t, b->name, strlen(b->name));
    foreign_put(&t, "\x1e", 1);
    char code = result != NULL ? plum_ty_ffi_code(result) : 'n';
    foreign_put(&t, code != 0 ? &code : "i", 1);
    for (size_t i = 0; i < b->param_count; i++) {
        const PlumSymbol *sym = b->params[i].symbol;
        code = sym != NULL && sym->ty != NULL ? plum_ty_ffi_code(sym->ty) : 0;
        foreign_put(&t, code != 0 ? &code : "i", 1);
    }
    const PlumSource *src = c->diags != NULL ? c->diags->source : NULL;
    const char *path = src != NULL && src->path != NULL && src->path[0] != '<' ? src->path : "";
    size_t dir = 0;
    for (size_t i = 0; path[i] != '\0'; i++) {
        if (path[i] == '/' || path[i] == '\\') {
            dir = i + 1;
        }
    }
    for (size_t i = 0; i < b->foreign->library_count; i++) {
        const char *lib = b->foreign->libraries[i];
        foreign_put(&t, "\x1e", 1);
        foreign_put(&t, lib, strlen(lib));
        foreign_put(&t, "\x1f", 1);
        bool relative = strncmp(lib, "./", 2) == 0 || strncmp(lib, "../", 3) == 0 ||
                        strncmp(lib, ".\\", 2) == 0 || strncmp(lib, "..\\", 3) == 0;
        if (relative && dir > 0) {
            foreign_put(&t, path, dir);
        }
        foreign_put(&t, lib, strlen(lib));
    }
    uint32_t line = b->span.line;
    emit_const(c, plum_str_value(t.items, t.len), b->span);
    plum_array_free(&t);
    for (size_t i = 0; i < b->param_count; i++) {
        op1(c, PLUM_OP_GET_LOCAL, (uint16_t)i, line);
    }
    const PlumNativeFunction *call = plum_native_function(&plum_module_ffi_core, "call");
    op2(c, PLUM_OP_CALL_NATIVE, (uint16_t)plum_native_id(call), (uint16_t)(b->param_count + 1),
        line);
    op(c, PLUM_OP_RETURN, line);
}

static void compile_function_body(Compiler *c, PlumFunction *fn, const PlumParam *params,
                                  size_t param_count, const PlumExpr *arrow, const PlumStmt *body,
                                  int depth, const PlumTy *result, PlumSymbol *self,
                                  PlumSymbol *receiver, const PlumBranch *decl) {
    FnState fs;
    memset(&fs, 0, sizeof fs);
    fs.enclosing = c->fs;
    fs.fn = fn;
    fs.depth = depth;
    fs.self = self;
    fs.decl = decl;
    fn->path = c->path;
    PlumTy *outer_result = c->result;
    c->fs = &fs;
    c->result = (PlumTy *)result;

    if (receiver != NULL) {
        new_local(c, receiver, receiver->span); /* a method's self is its first argument */
        box_if_captured(c, receiver, receiver->span);
    }
    for (size_t i = 0; i < param_count; i++) {
        new_local(c, params[i].symbol, params[i].span);
    }
    for (size_t i = 0; i < param_count; i++) {
        box_if_captured(c, params[i].symbol, params[i].span); /* shared with closures */
    }
    bool returns_value = result != NULL && result->kind != PLUM_TY_NONE;
    if (arrow != NULL) {
        cover(c, arrow->span.line); /* `=> expression`: no statement to count */
    }
    if (arrow != NULL && returns_value) {
        compile_return(c, arrow, arrow->span.line);
    } else if (arrow != NULL) {
        compile_expr(c, arrow);
        op(c, PLUM_OP_POP, arrow->span.line);
        op(c, PLUM_OP_RETURN_NONE, arrow->span.line);
    } else if (decl != NULL && decl->foreign != NULL) {
        compile_foreign_body(c, decl, result);
    } else if (body != NULL) {
        const PlumStmt *const *stmts = (const PlumStmt *const *)body->as.block.stmts;
        size_t n = body->kind == PLUM_STMT_BLOCK ? body->as.block.count : 0;
        for (size_t i = 0; i < n; i++) {
            compile_stmt(c, stmts[i]);
        }
        op(c, PLUM_OP_RETURN_NONE, body->span.line);
    }
    finish_moves(&fs);

    /* What a closure of this function captures, in order. */
    fn->capture_count = (int)fs.captures.len;
    if (fs.captures.len > 0) {
        fn->captures = plum_alloc_zeroed(fs.captures.len, sizeof(PlumCapture));
        for (size_t i = 0; i < fs.captures.len; i++) {
            fn->captures[i] = fs.captures.items[i].from;
        }
    }
    plum_array_free(&fs.captures);
    c->fs = fs.enclosing;
    c->result = outer_result;
}

static void compile_function(Compiler *c, PlumFunction *fn, const PlumBranch *b, int depth,
                             const PlumTy *result, PlumSymbol *self) {
    compile_function_body(c, fn, b->params, b->param_count, b->arrow, b->body, depth, result, self,
                          NULL, b);
}

static void compile_method_body(Compiler *c, PlumFunction *fn, const PlumBranch *m) {
    compile_function_body(c, fn, m->params, m->param_count, m->arrow, m->body, 1,
                          m->ty != NULL ? m->ty->as.func.result : NULL, NULL, m->self, NULL);
}

PlumCompiled plum_compile(const PlumProgram *program, PlumInterner *names, PlumDiagList *diags) {
    PlumCompileModule one = {program, diags, NULL, false};
    return plum_compile_modules(&one, 1, names);
}

/* A module's name for its top-level code in stack traces: "<module shapes>". */
static const char *module_function_name(Compiler *c, const char *path) {
    const char *base = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    size_t len = strlen(base);
    if (len > 5 && strcmp(base + len - 5, ".plum") == 0) {
        len -= 5;
    }
    char name[160];
    snprintf(name, sizeof name, "<module %.*s>", (int)(len < 140 ? len : 140), base);
    return plum_intern_cstr(c->names, name);
}

static void compiler_init(Compiler *c, PlumInterner *names) {
    memset(c, 0, sizeof *c);
    c->names = names;
    c->cover_module = -1;
    plum_map_init(&c->trees);
    plum_map_init(&c->method_ids);
}

static size_t error_count(const PlumCompileModule *modules, size_t count) {
    size_t errors = 0;
    for (size_t m = 0; m < count; m++) {
        errors += modules[m].diags->errors;
    }
    return errors;
}

/*
 * The REPL prints the value of an entry that is one expression, with its
 * type: `= 42 : int`, through drop (so objects print with their to_str()).
 * A none value prints nothing.
 */
static void compile_echo(Compiler *c, const PlumStmt *s) {
    const PlumExpr *e = s->as.expr;
    uint32_t line = s->span.line;
    compile_expr(c, e);
    if (e->ty == NULL || e->ty->kind == PLUM_TY_NONE) {
        op(c, PLUM_OP_POP, line);
        return;
    }
    uint16_t slot = new_local(c, NULL, s->span);
    op1(c, PLUM_OP_SET_LOCAL, slot, line);
    op1(c, PLUM_OP_GET_LOCAL, slot, line);
    op(c, PLUM_OP_IS_NONE, line);
    size_t skip = emit_jump(c, PLUM_OP_JUMP_IF_TRUE_KEEP, line);
    op(c, PLUM_OP_POP, line);
    char type[128] = ": ";
    plum_ty_text(e->ty, type + 2, sizeof type - 2);
    emit_const(c, plum_obj(&plum_string_new("=", 1)->obj), s->span);
    op1(c, PLUM_OP_GET_LOCAL, slot, line);
    emit_const(c, plum_obj(&plum_string_new(type, strlen(type))->obj), s->span);
    op2(c, PLUM_OP_CALL_BUILTIN, (uint16_t)builtin_id("drop"), 3, line);
    patch_jump(c, skip, s->span);
    op(c, PLUM_OP_POP, line);
}

/*
 * Compile `modules` (imports first, the program's own last) into `c`,
 * whose global slots, trees and methods may already hold earlier ones.
 * With `echo`, a last module that is one expression prints its value.
 * Returns the new <main>, or NULL after errors.
 */
/* A global slot for each name of a module-level `plant (a, b) = ...`. */
static void global_pattern(Compiler *c, const PlumExpr *p, PlumDiagList *diags) {
    for (size_t i = 0; i < p->as.list.count; i++) {
        const PlumExpr *item = p->as.list.items[i];
        if (item->kind == PLUM_EXPR_TUPLE) {
            global_pattern(c, item, diags);
        } else if (item->kind == PLUM_EXPR_NAME && item->symbol != NULL) {
            if (c->global_count >= MAX_SLOTS) {
                plum_diag_error(diags, item->span, "E0602",
                                "the program has more than 65535 module variables and functions");
                return;
            }
            item->symbol->slot = c->global_count++;
            item->symbol->has_slot = true;
        }
    }
}

static PlumFunction *compile_program(Compiler *c, const PlumCompileModule *modules, size_t count,
                                     bool echo) {
    size_t errors_before = error_count(modules, count);
    for (size_t m = 0; m < count; m++) {
        c->covering = c->covering || modules[m].cover;
    }

    PlumFunction *main = plum_function_new("<main>", 0);
    FnState fs;
    memset(&fs, 0, sizeof fs);
    fs.fn = main;
    c->fs = &fs;

    /* Every module variable and function gets a global slot. */
    for (size_t m = 0; m < count; m++) {
        const PlumProgram *program = modules[m].program;
        for (size_t i = 0; i < program->count; i++) {
            PlumSymbol *sym = program->stmts[i]->symbol;
            PlumStmtKind k = program->stmts[i]->kind;
            if (k == PLUM_STMT_DECL && program->stmts[i]->as.decl.pattern != NULL) {
                /* plant (a, b) = ...: a slot for each name */
                global_pattern(c, program->stmts[i]->as.decl.pattern, modules[m].diags);
            }
            if (sym != NULL && (k == PLUM_STMT_DECL || k == PLUM_STMT_BRANCH)) {
                if (c->global_count >= MAX_SLOTS) {
                    plum_diag_error(modules[m].diags, program->stmts[i]->span, "E0602",
                                    "the program has more than 65535 module variables and "
                                    "functions");
                    break;
                }
                sym->slot = c->global_count++;
                sym->has_slot = true;
            }
        }
    }

    /* Every method's function, so a direct call can name one compiled later. */
    for (size_t m = 0; m < count; m++) {
        const PlumProgram *program = modules[m].program;
        for (size_t i = 0; i < program->count; i++) {
            const PlumStmt *s = program->stmts[i];
            if (s->kind == PLUM_STMT_TREE || s->kind == PLUM_STMT_TRAIT) {
                declare_methods(c, s);
            }
        }
    }

    /* Module functions exist before the first statement runs, so they can
     * be called before their declaration. */
    for (size_t m = 0; m < count; m++) {
        const PlumProgram *program = modules[m].program;
        c->diags = modules[m].diags;
        c->path = modules[m].path;
        c->cover_module = modules[m].cover ? (int)m : -1;
        for (size_t i = 0; i < program->count; i++) {
            const PlumStmt *s = program->stmts[i];
            if (s->kind != PLUM_STMT_BRANCH || s->symbol == NULL || !s->symbol->has_slot) {
                continue;
            }
            PlumFunction *fn = plum_function_new(s->as.branch.name, (int)s->as.branch.param_count);
            plum_retain(plum_obj(&fn->obj));
            emit_const(c, plum_obj(&fn->obj), s->span);
            op1(c, PLUM_OP_SET_GLOBAL, (uint16_t)s->symbol->slot, s->span.line);
            compile_function(c, fn, &s->as.branch, 1,
                             s->symbol->ty != NULL ? s->symbol->ty->as.func.result : NULL, NULL);
            plum_release(plum_obj(&fn->obj));
        }
        /* Methods: functions whose first argument is the object. */
        for (size_t i = 0; i < program->count; i++) {
            const PlumStmt *s = program->stmts[i];
            if (s->kind == PLUM_STMT_TREE || s->kind == PLUM_STMT_TRAIT) {
                compile_methods(c, s);
            }
        }
    }

    /*
     * Each imported module's top-level code is a function of its own (so
     * errors name its file), called once, in order, before the program's.
     */
    for (size_t m = 0; m < count; m++) {
        const PlumProgram *program = modules[m].program;
        c->diags = modules[m].diags;
        c->path = modules[m].path;
        c->cover_module = modules[m].cover ? (int)m : -1;
        bool last = m + 1 == count;
        PlumFunction *body = main;
        FnState module_fs;
        if (!last) {
            body = plum_function_new(module_function_name(c, modules[m].path), 0);
            body->path = modules[m].path;
            memset(&module_fs, 0, sizeof module_fs);
            module_fs.fn = body;
            module_fs.enclosing = &fs;
            c->fs = &module_fs;
        }
        for (size_t i = 0; i < program->count; i++) {
            const PlumStmt *s = program->stmts[i];
            if (last && echo && program->count == 1 && s->kind == PLUM_STMT_EXPR) {
                compile_echo(c, s);
            } else if (s->kind != PLUM_STMT_BRANCH) {
                compile_stmt(c, s);
            }
        }
        uint32_t end = program->count > 0 ? program->stmts[program->count - 1]->span.line : 1;
        op(c, PLUM_OP_RETURN_NONE, end);
        finish_moves(c->fs);
        if (!last) {
            c->fs = &fs;
            c->path = NULL;
            c->cover_module = -1;
            emit_const(c, plum_obj(&body->obj), (PlumSpan){0, 0, 1, 1}); /* the constant owns it */
            op1(c, PLUM_OP_CALL, 0, 1);
            op(c, PLUM_OP_POP, 1);
        }
    }
    c->path = NULL;
    c->cover_module = -1;
    c->fs = NULL;

    /* The built-in error trees, and the numbers of the methods printing,
     * comparing and sorting call. */
    for (int k = 0; k < PLUM_ERROR_COUNT; k++) {
        builtin_error_info(c, plum_error_name((PlumErrorKind)k));
    }
    method_id(c, "to_str");
    method_id(c, "equals");
    method_id(c, "compare");
    method_id(c, "to_str_precision");

    if (error_count(modules, count) != errors_before) {
        plum_release(plum_obj(&main->obj));
        return NULL;
    }
    return main;
}

/* What the VM needs besides <main>; the error trees are borrowed from `c`. */
static void describe(Compiler *c, PlumCompiled *out) {
    out->global_count = c->global_count;
    for (int k = 0; k < PLUM_ERROR_COUNT; k++) {
        out->errors[k] = builtin_error_info(c, plum_error_name((PlumErrorKind)k));
    }
    out->to_str = method_id(c, "to_str");
    out->equals = method_id(c, "equals");
    out->compare = method_id(c, "compare");
    out->to_str_precision = method_id(c, "to_str_precision");
}

PlumCompiled plum_compile_modules(const PlumCompileModule *modules, size_t count,
                                  PlumInterner *names) {
    Compiler c;
    compiler_init(&c, names);
    c.whole_program = true; /* nothing compiled later can extend its trees */
    PlumFunction *main = compile_program(&c, modules, count, false);

    PlumCompiled out;
    memset(&out, 0, sizeof out);
    out.main = main;
    describe(&c, &out);
    for (int k = 0; k < PLUM_ERROR_COUNT; k++) {
        plum_retain(plum_obj(&out.errors[k]->obj));
    }
    fill_method_tables(&c);
    /* The program keeps the methods; trees' tables only point at them. */
    out.method_count = (int)c.methods.len;
    out.methods = plum_alloc_zeroed(c.methods.len > 0 ? c.methods.len : 1, sizeof(PlumFunction *));
    for (size_t i = 0; i < c.methods.len; i++) {
        out.methods[i] = c.methods.items[i].fn;
    }
    plum_array_free(&c.methods);
    if (main != NULL && c.probes.len > 0) {
        out.probe_count = c.probes.len;
        out.probes = c.probes.items; /* the program keeps the array */
    } else {
        plum_array_free(&c.probes);
    }
    plum_array_free(&c.program_trees);
    plum_array_free(&c.user_trees);
    plum_map_free(&c.method_ids);
    /* the constants that use a tree info hold it now */
    size_t cursor = 0;
    const PlumMapEntry *entry;
    while ((entry = plum_map_next(&c.trees, &cursor)) != NULL) {
        plum_release(plum_obj(&((PlumTreeInfo *)entry->value)->obj));
    }
    plum_map_free(&c.trees);
    return out;
}

void plum_compiled_free(PlumCompiled *compiled) {
    if (compiled->main != NULL) {
        plum_release(plum_obj(&compiled->main->obj));
        compiled->main = NULL;
    }
    for (int i = 0; i < compiled->method_count; i++) {
        plum_release(plum_obj(&compiled->methods[i]->obj));
    }
    plum_free(compiled->methods);
    compiled->methods = NULL;
    compiled->method_count = 0;
    plum_free(compiled->probes);
    compiled->probes = NULL;
    compiled->probe_count = 0;
    for (int k = 0; k < PLUM_ERROR_COUNT; k++) {
        if (compiled->errors[k] != NULL) {
            plum_release(plum_obj(&compiled->errors[k]->obj));
            compiled->errors[k] = NULL;
        }
    }
}

/* ------------------------------------------------------------------ */
/* The REPL: one compiler for the whole session                        */
/* ------------------------------------------------------------------ */

/*
 * Global slots, tree infos, method numbers and methods stay here from one
 * entry to the next, so an object made by an earlier entry has the same
 * tree, and finds the same methods, as the code of a later one.
 */
struct PlumReplCompiler {
    Compiler c;
};

PlumReplCompiler *plum_repl_compiler_new(PlumInterner *names) {
    PlumReplCompiler *rc = plum_alloc_zeroed(1, sizeof *rc);
    compiler_init(&rc->c, names);
    return rc;
}

bool plum_repl_compile(PlumReplCompiler *rc, const PlumCompileModule *modules, size_t count,
                       bool echo, PlumCompiled *out) {
    memset(out, 0, sizeof *out);
    PlumFunction *main = compile_program(&rc->c, modules, count, echo);
    /* Every tree's table again, even after errors: this entry may have
     * added trees, and method names the older tables need room for. */
    fill_method_tables(&rc->c);
    if (main == NULL) {
        return false;
    }
    out->main = main;
    describe(&rc->c, out);
    return true;
}

void plum_repl_compiler_free(PlumReplCompiler *rc) {
    if (rc == NULL) {
        return;
    }
    Compiler *c = &rc->c;
    for (size_t i = 0; i < c->methods.len; i++) {
        plum_release(plum_obj(&c->methods.items[i].fn->obj));
    }
    plum_array_free(&c->methods);
    plum_array_free(&c->user_trees);
    plum_map_free(&c->method_ids);
    size_t cursor = 0;
    const PlumMapEntry *entry;
    while ((entry = plum_map_next(&c->trees, &cursor)) != NULL) {
        plum_release(plum_obj(&((PlumTreeInfo *)entry->value)->obj));
    }
    plum_map_free(&c->trees);
    plum_free(rc);
}
