//
// Created by jackisaac on 12/17/26.
//
// private: shared by the sources of this program, it is not part of the public API in include/
//

#ifndef EPUB2PDF_COMMON_STRING_OPS_H
#define EPUB2PDF_COMMON_STRING_OPS_H

/* true if the text in [p, end) begins with prefix. the text does not need a '\0', end is its limit */
bool starts_with(const char *p, const char *end, const char *prefix);

/* strcmp for names that hold numbers: the runs of digits of both are compared as numbers, so "ch2.xhtml" is
 * before "ch10.xhtml" and "ch02" is before "ch2". negative, zero or positive like strcmp, and zero only for equal
 * strings, names that differ only in the zeros in front of a number are told apart by the last resort of strcmp */
int natural_compare(const char *a, const char *b);

#endif //EPUB2PDF_COMMON_STRING_OPS_H
