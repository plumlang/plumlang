/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The parser turns tokens into a syntax tree (spec sections 4 to 9).
 *
 * Expressions are parsed by precedence (Pratt parsing) with the levels of
 * spec section 4.8. On a syntax error the parser reports it once, returns
 * an ERROR node, and stays quiet until it resynchronises at the next
 * statement, so one mistake gives one message.
 */
#ifndef PLUM_PARSER_PARSER_H
#define PLUM_PARSER_PARSER_H

#include "diag/diag.h"
#include "lexer/lexer.h"
#include "parser/ast.h"
#include "util/arena.h"
#include "util/intern.h"

typedef struct PlumParser {
    const PlumToken *tokens;
    size_t count;
    size_t pos;
    PlumArena *arena;
    PlumInterner *names;
    PlumDiagList *diags;
    bool panic;   /* an error was reported; stay quiet until resynchronised */
    int depth;    /* how deep the syntax tree being built is (PLUM_MAX_NESTING) */
    bool arm;     /* parsing the statement of a match arm: a ',' also ends it */
    bool pattern; /* parsing a match pattern: `(a, b) =>` is a tuple, not a lambda */
} PlumParser;

/*
 * How deep a syntax tree may be: brackets, blocks, types and operators
 * inside each other, each operator of a chain like `a + b + c` counting
 * one. Every later stage walks the tree recursively, so this keeps them
 * within the C stack (E0218). No program written by hand comes near it.
 */
#define PLUM_MAX_NESTING 1000

/* The most parameters a function, lambda, kind case or function type may
 * have (E0219), and the most fields a tree may have with its parents'
 * (E0429): calls are compiled for up to this many arguments. */
#define PLUM_MAX_PARAMS 255

/* The most items a tuple may have (E0221). */
#define PLUM_MAX_TUPLE 255

/* `tokens` must end with EOF, as plum_lex leaves them. */
void plum_parser_init(PlumParser *p, const PlumTokenList *tokens, PlumArena *arena,
                      PlumInterner *names, PlumDiagList *diags);

PlumExpr *plum_parse_expr(PlumParser *p);
PlumType *plum_parse_type(PlumParser *p);

/* Parse a whole file. The program lives in the arena. */
PlumProgram plum_parse_program(PlumParser *p);

#endif /* PLUM_PARSER_PARSER_H */
