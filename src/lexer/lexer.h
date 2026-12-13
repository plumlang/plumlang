/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The lexer turns a source file into tokens (spec section 2).
 *
 * Statements end at NEWLINE tokens. A newline produces no token inside
 * ( ) or [ ], inside a string interpolation, after `{`, after a token that
 * cannot end a statement (a binary operator, `,`, `.`, `->`, `=>`, `=`),
 * or after another NEWLINE. The token list always ends with NEWLINE (if
 * there were any tokens) and then EOF.
 *
 * Interpolated strings are split: "a{x}b{y:.2}c" becomes
 * STRING_HEAD(a) IDENT(x) STRING_MID(b) IDENT(y) FORMAT(.2) STRING_TAIL(c).
 * A '{' in a format nests an expression for the width or precision:
 * "{x:<{w}}" is STRING_HEAD() IDENT(x) FORMAT_HEAD(<) IDENT(w) FORMAT()
 * STRING_TAIL(). A raw string, r"..." or r"""...""", is one STRING token.
 *
 * Errors are added to the diagnostics list and lexing carries on, so one
 * run reports every problem; the token list stays usable.
 *
 * Comments produce no tokens. `plum fmt` asks for them on the side, with
 * plum_lex_comments, so it can put them back; the language server does
 * too, for doc comments (parser/doc.h). A block comment `#[ ... ]#` nests,
 * may span lines, and counts as a space: its line breaks end nothing.
 */
#ifndef PLUM_LEXER_LEXER_H
#define PLUM_LEXER_LEXER_H

#include "diag/diag.h"
#include "lexer/token.h"
#include "util/arena.h"
#include "util/array.h"
#include "util/intern.h"

typedef PLUM_ARRAY(PlumToken) PlumTokenList;

typedef enum PlumCommentKind {
    PLUM_COMMENT_LINE,  /* `# ...` to the end of the line */
    PLUM_COMMENT_DOC,   /* `## ...` to the end of the line (not `###`) */
    PLUM_COMMENT_BLOCK, /* `#[ ... ]#`, nested ones included */
} PlumCommentKind;

/* A comment: its span runs from the '#' to the end of the line, or to the
 * end of the closing `]#` of a block comment. */
typedef struct PlumComment {
    PlumSpan span;
    PlumCommentKind kind;
    uint32_t end_line; /* the line it ends on (a block comment may span lines) */
    bool own_line;     /* nothing but spaces before it on its line */
} PlumComment;

typedef PLUM_ARRAY(PlumComment) PlumCommentList;

/*
 * Lex `source` into `out`. Decoded string text lives in `arena`; names are
 * interned in `names`; errors go to `diags`.
 */
void plum_lex(const PlumSource *source, PlumArena *arena, PlumInterner *names, PlumDiagList *diags,
              PlumTokenList *out);

/* The same, and every comment, in source order, into `comments`. */
void plum_lex_comments(const PlumSource *source, PlumArena *arena, PlumInterner *names,
                       PlumDiagList *diags, PlumTokenList *out, PlumCommentList *comments);

/* Is the word (of `len` bytes) a keyword, like `plant` or `true`? */
bool plum_is_keyword(const char *word, size_t len);

/* The keywords, in alphabetical order: the i-th, or NULL past the end. */
const char *plum_keyword_at(size_t i);

#endif /* PLUM_LEXER_LEXER_H */
