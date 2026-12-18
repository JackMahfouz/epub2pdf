//
// Created by jackisaac on 12/18/26.
//
#include <common/memory_ops.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void *realloc_zeroed(void *ptr, size_t old_count, size_t new_count, size_t size) {
    if (new_count == 0 || size == 0) {
        errno = EINVAL;
        return NULL;
    }
    if (new_count > SIZE_MAX / size) {
        errno = ENOMEM;
        return NULL;
    }

    void *grown = realloc(ptr, new_count * size);
    if (grown != NULL && new_count > old_count) {
        /* realloc keeps what was there and leaves the added memory as it finds it */
        memset((unsigned char *)grown + old_count * size, 0, (new_count - old_count) * size);
    }
    return grown;
}
