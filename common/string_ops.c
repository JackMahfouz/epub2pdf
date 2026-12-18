//
// Created by jackisaac on 12/17/26.
//
#include <common/string_ops.h>
#include <string.h>

bool starts_with(const char *p, const char *end, const char *prefix) {
    size_t n = strlen(prefix);
    return (size_t)(end - p) >= n && memcmp(p, prefix, n) == 0;
}
