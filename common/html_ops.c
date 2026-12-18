//
// Created by jackisaac on 12/17/26.
//
#include <common/html_ops.h>
#include <common/macros.h>
#include <string.h>
#include <strings.h>

/* elements that are never drawn, a style attribute on them is only noise */
static const char *const non_visual[] = {"head", "title", "meta", "link", "script", "style", "base"};

bool is_tag(const tag_t *tag, const char *name) {
    size_t n = strlen(name);
    return tag->name_len == n && strncasecmp(tag->name, name, n) == 0;
}

const attr_t *find_attr(const tag_t *tag, const char *name) {
    size_t n = strlen(name);
    for (size_t i = 0; i < tag->attr_count; i++) {
        const attr_t *attr = &tag->attrs[i];
        if (attr->name_len == n && strncasecmp(attr->name, name, n) == 0) {
            return attr;
        }
    }
    return NULL;
}

bool is_stylesheet_link(const tag_t *tag) {
    const attr_t *rel = find_attr(tag, "rel");
    if (!is_tag(tag, "link") || !rel || !rel->value) {
        return false;
    }

    const size_t n = strlen("stylesheet");
    for (size_t i = 0; i + n <= rel->value_len; i++) {
        if (strncasecmp(rel->value + i, "stylesheet", n) == 0) {
            return true;
        }
    }
    return false;
}

bool is_non_visual(const tag_t *tag) {
    for (size_t i = 0; i < ARRAY_LEN(non_visual); i++) {
        if (is_tag(tag, non_visual[i])) {
            return true;
        }
    }
    return false;
}
