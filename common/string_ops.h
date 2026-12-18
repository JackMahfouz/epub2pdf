//
// Created by jackisaac on 12/17/26.
//
// private: shared by the sources of this program, it is not part of the public API in include/
//

#ifndef EPUB2PDF_COMMON_STRING_OPS_H
#define EPUB2PDF_COMMON_STRING_OPS_H

/* true if the text in [p, end) begins with prefix. the text does not need a '\0', end is its limit */
bool starts_with(const char *p, const char *end, const char *prefix);

#endif //EPUB2PDF_COMMON_STRING_OPS_H
