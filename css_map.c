//
// Created by jackisaac on 12/17/26.
//
#define _GNU_SOURCE /* hcreate_r and friends, see css_table */
#include <css_map.h>
#include <epub.h>
#include <ctype.h>
#include <search.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CSS_TABLE_MIN 64
#define SELECTOR_MAX 256

/* one selector and the declarations mapped to it, the hashtable points at these */
typedef struct css_rule {
    struct css_rule *next;
    char *decls;                /* "prop: value; prop: value", no trailing ';' */
    char selector[];
} css_rule_t;

static css_rule_t *rules_head = NULL;
static css_rule_t *rules_tail = NULL;
static size_t rules_count = 0;
static size_t table_capacity = 0;

/* static storage like content_table (see content_map.c), hcreate_r needs the size up front so
 * add_rule rebuilds the table bigger from the rule list when it gets crowded */
static struct hsearch_data css_table;
static bool map_ready = false;

static css_rule_t *find_rule(const char *selector) {
    if (!map_ready) {
        return NULL;
    }

    ENTRY query = {.key = (char *)selector, .data = NULL};
    ENTRY *found = NULL;
    if (hsearch_r(query, FIND, &found, &css_table) == 0) {
        return NULL;
    }
    return found->data;
}

static bool rebuild_table(size_t capacity) {
    if (map_ready) {
        hdestroy_r(&css_table);
        map_ready = false;
    }

    if (hcreate_r(capacity, &css_table) == 0) {
        perror("hcreate_r");
        return false;
    }
    map_ready = true;
    table_capacity = capacity;

    for (css_rule_t *rule = rules_head; rule != NULL; rule = rule->next) {
        ENTRY item = {.key = rule->selector, .data = rule};
        ENTRY *stored = NULL;
        if (hsearch_r(item, ENTER, &stored, &css_table) == 0) {
            perror("hsearch_r");
            return false;
        }
    }
    return true;
}

static bool add_rule(const char *selector, const char *decls) {
    size_t decls_len = strlen(decls);

    css_rule_t *rule = find_rule(selector);
    if (rule != NULL) {
        size_t old_len = strlen(rule->decls);
        char *merged = realloc(rule->decls, old_len + 2 + decls_len + 1);
        if (!merged) {
            perror("realloc");
            return false;
        }
        memcpy(merged + old_len, "; ", 2);
        memcpy(merged + old_len + 2, decls, decls_len + 1);
        rule->decls = merged;
        return true;
    }

    /* keep the table at most 3/4 full, double hashing slows down when it fills up */
    if (!map_ready || rules_count + 1 > table_capacity * 3 / 4) {
        if (!rebuild_table(table_capacity ? table_capacity * 2 : CSS_TABLE_MIN)) {
            return false;
        }
    }

    size_t selector_len = strlen(selector);
    css_rule_t *created = calloc(1, sizeof(*created) + selector_len + 1);
    if (!created) {
        perror("calloc");
        return false;
    }
    created->decls = malloc(decls_len + 1);
    if (!created->decls) {
        perror("malloc");
        free(created);
        return false;
    }
    memcpy(created->selector, selector, selector_len + 1);
    memcpy(created->decls, decls, decls_len + 1);

    ENTRY item = {.key = created->selector, .data = created};
    ENTRY *stored = NULL;
    if (hsearch_r(item, ENTER, &stored, &css_table) == 0) {
        perror("hsearch_r");
        free(created->decls);
        free(created);
        return false;
    }

    if (rules_tail) {
        rules_tail->next = created;
    } else {
        rules_head = created;
    }
    rules_tail = created;
    rules_count++;
    return true;
}

static char *trim(char *text) {
    while (isspace((unsigned char)*text)) {
        text++;
    }
    size_t len = strlen(text);
    while (len > 0 && isspace((unsigned char)text[len - 1])) {
        text[--len] = '\0';
    }
    return text;
}

/* trims the declarations and drops the trailing ';' */
static char *clean_decls(char *text) {
    text = trim(text);
    size_t len = strlen(text);
    while (len > 0 && (text[len - 1] == ';' || isspace((unsigned char)text[len - 1]))) {
        text[--len] = '\0';
    }
    return text;
}

static bool is_ident(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '-';
}

/* writes the key of a selector the map can keep, false for everything else */
static bool simple_selector(const char *sel, char *key, size_t key_size) {
    size_t len = strlen(sel);
    if (len == 0 || len >= key_size) {
        return false;
    }

    if (len == 1 && sel[0] == '*') {
        memcpy(key, "*", 2);
        return true;
    }

    size_t i = 0;
    while (i < len && is_ident(sel[i])) {
        key[i] = (char)tolower((unsigned char)sel[i]);
        i++;
    }

    if (i < len) {
        if (sel[i] != '.' && sel[i] != '#') {
            return false;
        }
        key[i] = sel[i];
        i++;

        size_t name_start = i;
        while (i < len && is_ident(sel[i])) {
            key[i] = sel[i];
            i++;
        }
        /* nothing after the name: a second class, a pseudo class or a combinator is not supported */
        if (i == name_start || i != len) {
            return false;
        }
    }

    key[i] = '\0';
    return true;
}

static bool add_rules(char *selectors, char *decls) {
    decls = clean_decls(decls);
    /* nothing to inline, or nested rules */
    if (decls[0] == '\0' || strchr(decls, '{') != NULL) {
        return true;
    }

    char *sel = selectors;
    while (sel != NULL) {
        char *comma = strchr(sel, ',');
        if (comma) {
            *comma = '\0';
        }

        char key[SELECTOR_MAX];
        if (simple_selector(trim(sel), key, sizeof(key)) && !add_rule(key, decls)) {
            return false;
        }
        sel = comma ? comma + 1 : NULL;
    }
    return true;
}

static void strip_comments(char *css) {
    char *r = css;
    char *w = css;
    char quote = '\0';

    while (*r != '\0') {
        if (quote) {
            if (*r == '\\' && r[1] != '\0') {
                *w++ = *r++;
            } else if (*r == quote) {
                quote = '\0';
            }
            *w++ = *r++;
        } else if (*r == '"' || *r == '\'') {
            quote = *r;
            *w++ = *r++;
        } else if (r[0] == '/' && r[1] == '*') {
            char *close = strstr(r + 2, "*/");
            if (!close) {
                break;
            }
            r = close + 2;
            *w++ = ' ';
        } else {
            *w++ = *r++;
        }
    }
    *w = '\0';
}

/* p is at a '{': returns the position after the matching '}', NULL if it never closes */
static char *skip_braces(char *p) {
    int depth = 0;
    char quote = '\0';

    for (; *p != '\0'; p++) {
        if (quote) {
            if (*p == '\\' && p[1] != '\0') {
                p++;
            } else if (*p == quote) {
                quote = '\0';
            }
        } else if (*p == '"' || *p == '\'') {
            quote = *p;
        } else if (*p == '{') {
            depth++;
        } else if (*p == '}' && --depth == 0) {
            return p + 1;
        }
    }
    return NULL;
}

/* p is at the '@' of an @ rule: returns the position after it, either its ';' or its block */
static char *skip_at_rule(char *p) {
    char quote = '\0';

    for (; *p != '\0'; p++) {
        if (quote) {
            if (*p == '\\' && p[1] != '\0') {
                p++;
            } else if (*p == quote) {
                quote = '\0';
            }
        } else if (*p == '"' || *p == '\'') {
            quote = *p;
        } else if (*p == ';') {
            return p + 1;
        } else if (*p == '{') {
            char *after = skip_braces(p);
            return after ? after : p + strlen(p);
        }
    }
    return p;
}

static bool parse_css(char *css) {
    char *p = css;

    while (*p != '\0') {
        while (isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0') {
            break;
        }

        if (*p == '@') {
            p = skip_at_rule(p);
            continue;
        }

        char *open = strchr(p, '{');
        if (!open) {
            break;
        }
        char *after = skip_braces(open);
        if (!after) {
            break;
        }

        char *close = after - 1;
        *open = '\0';
        *close = '\0';
        if (!add_rules(p, open + 1)) {
            return false;
        }
        p = after;
    }
    return true;
}

bool load_css_map(const char *css_path) {
    size_t len = 0;
    char *css = read_epub_file(css_path, CSS_MAX_BYTES, &len);
    if (!css) {
        return false;
    }

    strip_comments(css);
    bool ok = parse_css(css);
    free(css);
    return ok;
}

const char *lookup_css_rule(const char *selector) {
    css_rule_t *rule = find_rule(selector);
    return rule ? rule->decls : NULL;
}

void clear_css_map(void) {
    css_rule_t *rule = rules_head;
    while (rule != NULL) {
        css_rule_t *next = rule->next;
        free(rule->decls);
        free(rule);
        rule = next;
    }
    rules_head = NULL;
    rules_tail = NULL;
    rules_count = 0;
    table_capacity = 0;

    if (map_ready) {
        hdestroy_r(&css_table);
        map_ready = false;
    }
}
