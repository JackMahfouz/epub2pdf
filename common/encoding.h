//
// Created by jackisaac on 12/17/26.
//
// private: shared by the sources of this program, it is not part of the public API in include/
//
// everything here is a macro, there is no encoding.c. a macro pastes its text where it is used, so
// its arguments can be evaluated more than once or not at all: pass plain variables or expressions
// without side effects (no i++ and no function calls that matter). the locals declared inside the
// macros start with b64_ / b64f_, do not give such names to the arguments
//

#ifndef EPUB2PDF_COMMON_ENCODING_H
#define EPUB2PDF_COMMON_ENCODING_H

#include <stddef.h>
#include <stdio.h>

#define BASE64_ALPHABET "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"

/* bytes read at once by PUT_BASE64_FILE, a multiple of 3 so that only the last block gets padding */
#define BASE64_BLOCK (3 * 1024)

/* the value 0..15 of the hex digit c, or -1 if c is not one. c is evaluated several times */
#define HEX_VALUE(c)                                                             \
    ((c) >= '0' && (c) <= '9' ? (c) - '0' :                                      \
     (c) >= 'a' && (c) <= 'f' ? (c) - 'a' + 10 :                                 \
     (c) >= 'A' && (c) <= 'F' ? (c) - 'A' + 10 : -1)

/* writes the n bytes at in (const unsigned char *) to out (FILE *) as base64, the '=' padding is
 * written when n is not a multiple of 3. so call it once on a whole input, or on blocks that are a
 * multiple of 3 bytes and only the last one can be shorter */
#define PUT_BASE64(in, n, out)                                                   \
    do {                                                                         \
        const unsigned char *b64_in = (in);                                      \
        const size_t b64_n = (n);                                                \
        FILE *b64_out = (out);                                                   \
                                                                                 \
        for (size_t b64_i = 0; b64_i < b64_n; b64_i += 3) {                      \
            const size_t b64_left = b64_n - b64_i;                               \
            unsigned b64_v = (unsigned)b64_in[b64_i] << 16;                      \
            if (b64_left > 1) {                                                  \
                b64_v |= (unsigned)b64_in[b64_i + 1] << 8;                       \
            }                                                                    \
            if (b64_left > 2) {                                                  \
                b64_v |= b64_in[b64_i + 2];                                      \
            }                                                                    \
                                                                                 \
            const char b64_quad[4] = {                                           \
                BASE64_ALPHABET[(b64_v >> 18) & 63],                             \
                BASE64_ALPHABET[(b64_v >> 12) & 63],                             \
                b64_left > 1 ? BASE64_ALPHABET[(b64_v >> 6) & 63] : '=',         \
                b64_left > 2 ? BASE64_ALPHABET[b64_v & 63] : '=',                \
            };                                                                   \
            fwrite(b64_quad, 1, sizeof(b64_quad), b64_out);                      \
        }                                                                        \
    } while (0)

/* streams the file in (FILE *) to out (FILE *) as base64, BASE64_BLOCK bytes at a time: the file is
 * never held in memory. ok (a bool variable) is set to false if reading in failed and is left
 * untouched otherwise, so it can be used as ok = ok && ...; errors of out are seen with ferror(out) */
#define PUT_BASE64_FILE(in, out, ok)                                             \
    do {                                                                         \
        FILE *b64f_in = (in);                                                    \
        FILE *b64f_out = (out);                                                  \
        unsigned char b64f_block[BASE64_BLOCK];                                  \
        size_t b64f_n;                                                           \
                                                                                 \
        while ((b64f_n = fread(b64f_block, 1, sizeof(b64f_block), b64f_in)) > 0) { \
            PUT_BASE64(b64f_block, b64f_n, b64f_out);                            \
        }                                                                        \
        if (ferror(b64f_in)) {                                                   \
            (ok) = false;                                                        \
        }                                                                        \
    } while (0)

#endif //EPUB2PDF_COMMON_ENCODING_H
