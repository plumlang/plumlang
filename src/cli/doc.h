/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * `plum doc` (docs/doc.md): API documentation from the `##` doc comments
 * of a package or a file, as a static HTML site, Markdown pages or JSON,
 * and `plum doc --test`, which runs the examples in them.
 *
 * src/cli/doc.c reads the source into the model below; src/cli/doc_write.c
 * writes it out.
 */
#ifndef PLUM_CLI_DOC_H
#define PLUM_CLI_DOC_H

#include <stdbool.h>
#include <stddef.h>

/* Run it with the arguments after `doc`. Returns the exit code: 0, 1 when
 * a file has syntax errors or an example failed, 2 for wrong usage, 3
 * when a path can't be read or the output can't be written. */
int plum_doc_command(int argc, char **argv);

typedef enum PlumDocKind {
    PLUM_DOC_FUNCTION, /* branch */
    PLUM_DOC_TREE,
    PLUM_DOC_TRAIT,
    PLUM_DOC_KIND,
    PLUM_DOC_CONSTANT, /* root */
    PLUM_DOC_FIELD,    /* of a tree */
    PLUM_DOC_METHOD,   /* of a tree or trait; `init` is the constructor */
    PLUM_DOC_CASE,     /* of a kind */
} PlumDocKind;

/* One public declaration. */
typedef struct PlumDocItem {
    PlumDocKind kind;
    char *name; /* "add" */
    char *id;   /* "Money.add": its anchor, unique in the module */
    /* As written, on one line, without the keyword: "add(other: Money) ->
     * Money", "Money : Comparable", "minor: int", "Circle(radius: float)",
     * "PI: float = 3.14159". */
    char *sig;
    char *doc;                   /* the doc comment's Markdown, or NULL */
    unsigned line;               /* of the declaration */
    unsigned doc_line;           /* of the doc comment's first line */
    struct PlumDocItem *members; /* fields, methods and cases */
    size_t member_count;
} PlumDocItem;

typedef struct PlumDocModule {
    char *name; /* as seeded: "money", "money.palette.dark"; a file's name */
    char *file; /* its path, from the package's directory */
    char *doc;  /* the module's doc comment, or NULL */
    unsigned doc_line;
    PlumDocItem *items;
    size_t item_count;
} PlumDocModule;

/* A package's modules (or one file's), with what plum.toml says. */
typedef struct PlumDocSet {
    char *name; /* the package's name; the file's module name */
    char *version, *description, *license, *repository; /* NULL for a file */
    PlumDocModule *modules;                             /* the lib module first */
    size_t module_count;
} PlumDocSet;

typedef enum PlumDocFormat {
    PLUM_DOC_HTML,
    PLUM_DOC_MARKDOWN,
    PLUM_DOC_JSON,
    PLUM_DOC_TABLE, /* a Markdown reference table per module, as docs/stdlib has */
} PlumDocFormat;

/* The keyword a kind of item is declared with ("branch", "tree", ...),
 * and its name in JSON ("function", "tree", ...). */
const char *plum_doc_keyword(PlumDocKind kind);
const char *plum_doc_kind_name(PlumDocKind kind);

/*
 * Write `set` into the directory `out` (made if it isn't there): for HTML
 * index.html and a page per module, for Markdown index.md and a page per
 * module, for tables a page per module, for JSON doc.json; `out` "-"
 * writes JSON to standard output.
 * Returns 0, or an errno code after printing which file failed.
 */
int plum_doc_write(const PlumDocSet *set, PlumDocFormat format, const char *out);

#endif /* PLUM_CLI_DOC_H */
