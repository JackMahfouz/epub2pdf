//
// Created by jackisaac on 12/18/26.
//
#include <common/text_ops.h>
#include <common/encoding.h>
#include <common/macros.h>
#include <string.h>

static const struct {
    const char *name;
    unsigned cp;
} entities[] = {
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", 0xA0}, {"shy", 0xAD},
    {"ndash", 0x2013}, {"mdash", 0x2014}, {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C},
    {"rdquo", 0x201D}, {"hellip", 0x2026}, {"bull", 0x2022}, {"middot", 0xB7}, {"copy", 0xA9}, {"reg", 0xAE},
    {"trade", 0x2122}, {"laquo", 0xAB}, {"raquo", 0xBB}, {"deg", 0xB0}, {"times", 0xD7}, {"euro", 0x20AC},
    {"pound", 0xA3}, {"ensp", 0x2002}, {"emsp", 0x2003}, {"thinsp", 0x2009},
};

unsigned entity_codepoint(const char *name, size_t len) {
    if (len == 0) {
        return '?';
    }

    if (name[0] == '#') {
        size_t i = 1;
        int base = 10;
        if (i < len && (name[i] == 'x' || name[i] == 'X')) {
            base = 16;
            i++;
        }
        if (i == len) {
            return '?';
        }
        unsigned long value = 0;
        for (; i < len; i++) {
            const int digit = HEX_VALUE(name[i]);
            if (digit < 0 || digit >= base) {
                return '?';
            }
            value = value * (unsigned long)base + (unsigned long)digit;
            if (value > 0x10FFFF) {
                return '?';
            }
        }
        return (unsigned)value;
    }

    for (size_t i = 0; i < ARRAY_LEN(entities); i++) {
        if (strlen(entities[i].name) == len && memcmp(entities[i].name, name, len) == 0) {
            return entities[i].cp;
        }
    }
    return '?';
}

size_t utf8_decode(const char *p, const char *end, unsigned *cp) {
    const unsigned char lead = (unsigned char)p[0];
    size_t extra;
    unsigned value;
    unsigned smallest;      /* the smallest value that needs this many bytes, below it the form is overlong */

    if (lead < 0x80) {
        *cp = lead;
        return 1;
    } else if ((lead & 0xE0) == 0xC0) {
        extra = 1;
        value = lead & 0x1Fu;
        smallest = 0x80;
    } else if ((lead & 0xF0) == 0xE0) {
        extra = 2;
        value = lead & 0x0Fu;
        smallest = 0x800;
    } else if ((lead & 0xF8) == 0xF0) {
        extra = 3;
        value = lead & 0x07u;
        smallest = 0x10000;
    } else {
        /* a continuation byte on its own, or a byte that is never part of utf-8 */
        *cp = '?';
        return 1;
    }

    size_t used = 1;
    while (used <= extra) {
        if (p + used >= end || ((unsigned char)p[used] & 0xC0) != 0x80) {
            *cp = '?';
            return used;
        }
        value = (value << 6) | ((unsigned char)p[used] & 0x3Fu);
        used++;
    }

    if (value < smallest || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) {
        *cp = '?';
    } else {
        *cp = value;
    }
    return used;
}
