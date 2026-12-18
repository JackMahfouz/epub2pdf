//
// Created by jackisaac on 12/18/26.
//
// private: shared by the sources of this program, it is not part of the public API in include/
//

#ifndef EPUB2PDF_COMMON_TEXT_OPS_H
#define EPUB2PDF_COMMON_TEXT_OPS_H

#include <stddef.h>

/* the character an entity stands for: name is what is written between the '&' and the ';' ("amp", "#38",
 * "#x26"), len its length. the named ones are the five of xml and the ones an ebook typically uses, any
 * character can be written as a numeric reference. '?' for an unknown entity or a number that is not
 * a unicode character */
unsigned entity_codepoint(const char *name, size_t len);

/* reads one utf-8 character from the text in [p, end), which must not be empty. returns the number
 * of bytes it took (at least 1) and puts the unicode code point in *cp. what is not valid utf-8, a byte that
 * cannot start a character, a character cut short, an overlong one, a surrogate or a value past U+10FFFF,
 * gives '?': one for the whole broken sequence, and the byte that broke it is not taken, so it is read again */
size_t utf8_decode(const char *p, const char *end, unsigned *cp);

#endif //EPUB2PDF_COMMON_TEXT_OPS_H
