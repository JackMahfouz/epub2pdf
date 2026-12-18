//
// Created by jackisaac on 12/18/26.
//
// private: shared by the sources of this program, it is not part of the public API in include/
//

#ifndef EPUB2PDF_COMMON_MEMORY_OPS_H
#define EPUB2PDF_COMMON_MEMORY_OPS_H

#include <stddef.h>

/* realloc for an array whose new elements start as zero bits.
 * ptr holds old_count elements of size bytes (NULL and 0 for a first allocation), it is resized to hold
 * new_count of them. the elements that were there keep their value, the ones added past old_count are zeroed.
 * returns the new array, ptr must not be used any more then. on failure NULL is returned with errno set,
 * and ptr is left untouched and still valid: the memory ran out (ENOMEM), the size overflows (ENOMEM), or
 * new_count or size is 0 (EINVAL, realloc to a size of 0 is undefined behavior since C23) */
void *realloc_zeroed(void *ptr, size_t old_count, size_t new_count, size_t size);

#endif //EPUB2PDF_COMMON_MEMORY_OPS_H
