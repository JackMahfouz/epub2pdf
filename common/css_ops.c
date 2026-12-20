//
// Created by jackisaac on 12/18/26.
//
#include <common/css_ops.h>
#include <common/macros.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
    const char *text;
    size_t len;
} span_t;

static span_t trim(const char *p, const char *end) {
    while (p < end && isspace((unsigned char)*p)) {
        p++;
    }
    while (end > p && isspace((unsigned char)end[-1])) {
        end--;
    }
    return (span_t){p, (size_t)(end - p)};
}

/* the value of the last declaration of the property, without a trailing "!important".
 * the ';' inside of quotes or of parentheses (url(data:...;base64,...)) does not end a declaration */
static bool last_value(const char *decls, const char *property, span_t *value) {
    const size_t property_len = strlen(property);
    bool found = false;
    const char *p = decls;

    while (*p != '\0') {
        const char *start = p;
        int depth = 0;
        char quote = '\0';
        for (; *p != '\0'; p++) {
            if (quote != '\0') {
                quote = *p == quote ? '\0' : quote;
            } else if (*p == '"' || *p == '\'') {
                quote = *p;
            } else if (*p == '(') {
                depth++;
            } else if (*p == ')' && depth > 0) {
                depth--;
            } else if (*p == ';' && depth == 0) {
                break;
            }
        }
        const char *stop = p;
        if (*p == ';') {
            p++;
        }

        const char *colon = memchr(start, ':', (size_t)(stop - start));
        if (!colon) {
            continue;
        }
        const span_t name = trim(start, colon);
        if (name.len != property_len || strncasecmp(name.text, property, property_len) != 0) {
            continue;
        }

        span_t v = trim(colon + 1, stop);
        static const char important[] = "!important";
        if (v.len >= sizeof(important) - 1 &&
            strncasecmp(v.text + v.len - (sizeof(important) - 1), important, sizeof(important) - 1) == 0) {
            v = trim(v.text, v.text + v.len - (sizeof(important) - 1));
        }
        *value = v;
        found = true;
    }
    return found && value->len > 0;
}

static bool is_word(span_t value, const char *word) {
    return value.len == strlen(word) && strncasecmp(value.text, word, value.len) == 0;
}

bool css_font_weight(const char *decls, bool *bold) {
    span_t value;
    if (!last_value(decls, "font-weight", &value)) {
        return false;
    }

    if (is_word(value, "bold") || is_word(value, "bolder")) {
        *bold = true;
        return true;
    }
    if (is_word(value, "normal") || is_word(value, "lighter")) {
        *bold = false;
        return true;
    }

    /* 100 to 900 */
    if (value.len == 3 && isdigit((unsigned char)value.text[0]) && value.text[1] == '0' && value.text[2] == '0' &&
        value.text[0] != '0') {
        *bold = value.text[0] >= '6';
        return true;
    }
    return false;
}

static int clamp_pt(double pt) {
    if (pt < CSS_FONT_MIN_PT) {
        return CSS_FONT_MIN_PT;
    }
    if (pt > CSS_FONT_MAX_PT) {
        return CSS_FONT_MAX_PT;
    }
    return (int)(pt + 0.5);
}

static const struct {
    const char *name;
    double factor;      /* of the root size */
} size_keywords[] = {
    {"xx-small", 0.6}, {"x-small", 0.75}, {"small", 8.0 / 9.0}, {"medium", 1.0},
    {"large", 1.2}, {"x-large", 1.5}, {"xx-large", 2.0},
};

bool css_font_size(const char *decls, int parent_pt, int root_pt, int *size_pt) {
    span_t value;
    if (!last_value(decls, "font-size", &value)) {
        return false;
    }

    for (size_t i = 0; i < ARRAY_LEN(size_keywords); i++) {
        if (is_word(value, size_keywords[i].name)) {
            *size_pt = clamp_pt(root_pt * size_keywords[i].factor);
            return true;
        }
    }
    if (is_word(value, "smaller")) {
        *size_pt = clamp_pt(parent_pt / 1.2);
        return true;
    }
    if (is_word(value, "larger")) {
        *size_pt = clamp_pt(parent_pt * 1.2);
        return true;
    }

    /* a number and a unit, strtod needs a '\0' behind the number */
    char text[32];
    if (value.len == 0 || value.len >= sizeof(text)) {
        return false;
    }
    memcpy(text, value.text, value.len);
    text[value.len] = '\0';

    char *unit;
    const double number = strtod(text, &unit);
    if (unit == text || number < 0) {
        return false;
    }

    if (strcasecmp(unit, "pt") == 0) {
        *size_pt = clamp_pt(number);
    } else if (strcasecmp(unit, "px") == 0) {
        *size_pt = clamp_pt(number * 0.75);
    } else if (strcasecmp(unit, "em") == 0) {
        *size_pt = clamp_pt(number * parent_pt);
    } else if (strcasecmp(unit, "rem") == 0) {
        *size_pt = clamp_pt(number * root_pt);
    } else if (strcmp(unit, "%") == 0) {
        *size_pt = clamp_pt(number * parent_pt / 100.0);
    } else {
        return false;
    }
    return true;
}
