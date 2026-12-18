//
// Created by jackisaac on 12/18/26.
//

#ifndef EPUB2PDF_DRAW_OPS_H
#define EPUB2PDF_DRAW_OPS_H

#include <stdint.h>

/* what render tells pdf, one message of the ops queue (see ops_queue.h) for each op: the type of the message
 * is an op_type_t and its payload is described below. the payloads are plain C structures and arrays in the
 * byte order of this machine, they never leave the process.
 * render says what to draw, pdf decides how: the fonts, the width of a line, the pages are its business.
 *
 * a stream is a series of documents and ends with OP_END:
 *     (OP_DOC_BEGIN op* OP_DOC_END)* OP_END
 * every document starts with the regular font at OPS_BODY_SIZE_PT, no preformatted text, and nothing pending */

typedef enum {
    OP_DOC_BEGIN = 1,   /* payload: the path of the document, with its '\0' (for the messages of pdf) */
    OP_DOC_END,         /* no payload: the document is over, the line in progress is complete and the page is closed */
    OP_BLOCK,           /* payload: a block_kind_t in one byte */
    OP_STYLE,           /* payload: an op_style_t, the style of the text that follows */
    OP_PRE,             /* payload: one byte, 1 from here the white space of the text counts, 0 it does not again */
    OP_TEXT,            /* payload: up to OPS_TEXT_MAX unicode code points, uint32_t each, white space included */
    OP_IMAGE,           /* payload: an op_image_t, an image to draw here */
    OP_END,             /* no payload: the stream is complete, nothing more will come */
} op_type_t;

typedef enum {
    BLOCK_LINE,         /* the line in progress ends, the text goes on a new one (br, div, li, ...) */
    BLOCK_PARA,         /* the same, and some space is left between the paragraphs (p, h1, ul, ...) */
    BLOCK_CELL,         /* the word ends but the line goes on: the next cell of a table row (td, th) */
} block_kind_t;

/* the size of the text of a document that did not ask for another one */
#define OPS_BODY_SIZE_PT 11

/* the most code points of an OP_TEXT. a longer text is sent as several ops, in order */
#define OPS_TEXT_MAX 1024

/* an OP_STYLE always comes right after an OP_BLOCK, so it never changes the style in the middle of a line.
 * a style stays until the next OP_STYLE */
typedef struct {
    uint8_t bold;
    uint8_t size_pt;
} op_style_t;

/* the file is an image of the epub that render checked: a regular file inside of the extracted epub, whose
 * type is known. pdf is free to leave it out, it does not draw images yet */
typedef struct {
    char mime[32];      /* "image/png" and the like, with its '\0' */
    char path[];        /* the full path of the file, with its '\0' */
} op_image_t;

#endif //EPUB2PDF_DRAW_OPS_H
