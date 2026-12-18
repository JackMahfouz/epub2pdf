//
// Created by jackisaac on 12/17/26.
//
#include <common/string_ops.h>
#include <ctype.h>
#include <string.h>

bool starts_with(const char *p, const char *end, const char *prefix) {
    size_t n = strlen(prefix);
    return (size_t)(end - p) >= n && memcmp(p, prefix, n) == 0;
}

int natural_compare(const char *a, const char *b) {
    const char *x = a;
    const char *y = b;

    while (*x != '\0' && *y != '\0') {
        if (isdigit((unsigned char)*x) && isdigit((unsigned char)*y)) {
            while (*x == '0') {
                x++;
            }
            while (*y == '0') {
                y++;
            }
            size_t lx = 0;
            size_t ly = 0;
            while (isdigit((unsigned char)x[lx])) {
                lx++;
            }
            while (isdigit((unsigned char)y[ly])) {
                ly++;
            }
            /* without their leading zeros, the longer number is the larger one */
            if (lx != ly) {
                return lx < ly ? -1 : 1;
            }
            const int diff = memcmp(x, y, lx);
            if (diff != 0) {
                return diff;
            }
            x += lx;
            y += ly;
        } else {
            if (*x != *y) {
                return (unsigned char)*x - (unsigned char)*y;
            }
            x++;
            y++;
        }
    }
    if (*x != *y) {
        return (unsigned char)*x - (unsigned char)*y;
    }
    return strcmp(a, b);
}
