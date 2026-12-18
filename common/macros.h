//
// Created by jackisaac on 12/17/26.
//
// private: shared by the sources of this program, it is not part of the public API in include/
//

#ifndef EPUB2PDF_COMMON_MACROS_H
#define EPUB2PDF_COMMON_MACROS_H

/* number of elements of an array. it only works on a real array, on a pointer sizeof gives the
 * size of the pointer and the result is wrong without any warning */
#define ARRAY_LEN(array) (sizeof(array) / sizeof((array)[0]))

#endif //EPUB2PDF_COMMON_MACROS_H
