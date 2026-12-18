//
// Created by jackisaac on 12/17/26.
//
// private: shared by the sources of this program, it is not part of the public API in include/
//

#ifndef EPUB2PDF_COMMON_HTML_OPS_H
#define EPUB2PDF_COMMON_HTML_OPS_H

#include <stddef.h>

/* a start tag with more attributes than this is not read, see parse_start_tag in render.c */
#define MAX_ATTRS 32

typedef struct {
    const char *name;
    size_t name_len;
    const char *value;          /* NULL when the attribute has no value */
    size_t value_len;
} attr_t;

/* a start tag read in place, nothing is copied from the document */
typedef struct {
    const char *name;
    size_t name_len;
    attr_t attrs[MAX_ATTRS];
    size_t attr_count;
    bool self_closing;
    const char *end;            /* first byte after the '>' */
} tag_t;

/* true if the tag is called name, case ignored */
bool is_tag(const tag_t *tag, const char *name);

/* the attribute called name (case ignored), NULL if the tag does not have it */
const attr_t *find_attr(const tag_t *tag, const char *name);

/* true for <link rel="stylesheet">, the word can be one of several in rel */
bool is_stylesheet_link(const tag_t *tag);

/* true for the elements that are never drawn (head, title, meta, link, script, style, base) */
bool is_non_visual(const tag_t *tag);

#endif //EPUB2PDF_COMMON_HTML_OPS_H
