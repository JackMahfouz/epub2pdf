//
// Created by jackisaac on 12/18/26.
//

#ifndef EPUB2PDF_PDF_H
#define EPUB2PDF_PDF_H

#include <stdbool.h>
#include <ops_queue.h>

//TODO:
// 1- accept a file path to write the pdf to [DONE]
// 2- read the files rendered by the render function as stream [DONE]
// 3- save this stream to the pdf file. [DONE]

// NOTE: AFTER all TODOs are DONE /plan the IMPORTANT section.


// IMPORTANT: change the behavior of the render file so instead of saving the rendered html to a file, it should only
// write the intensions, and keep a cursor to track the place for reading. it then streams the rendered text to the pdf
// where the stream is saved to a disk file. both processes should work on parallel communicating. use a look free queue
// message passing (streaming)
// [DONE] render_epub (render.h) sends drawing ops (draw_ops.h) to an ops_queue_t (ops_queue.h), a lock free ring buffer
// whose two cursors are the write place of render and the read place of the pdf. write_pdf below receives them. the two
// run on two threads, convert_epub (convert.h) starts both.

/* writes to pdf_path a pdf (1.4) of the drawing ops it receives from the queue, until the stream ends (OP_END).
 * it is the consumer of the queue: meant to run on its own thread while render_epub, on another one, sends the
 * ops (see draw_ops.h). every op is drawn as it comes: the text is wrapped to the page, a block ends a line,
 * a paragraph leaves some space, a heading is bold and larger, and every document starts on a new page.
 * it is a text only pdf: the images (OP_IMAGE) and the other layout of the css are not drawn yet, and the text
 * is written in Helvetica (WinAnsi) so a character outside of the Latin alphabets is written as '?'.
 * the pdf is written next to pdf_path and renamed over it when it is complete, so an existing pdf_path
 * survives a failure. returns false, with no pdf written, on failure, on a stream that is broken or aborted
 * (the producer failed) and if there is no text at all. on failure the queue is aborted, so the producer,
 * if it is waiting for room in it, stops */
bool write_pdf(ops_queue_t *in, const char *pdf_path);

/* deletes the .part file write_pdf is writing, if there is one right now, and does nothing otherwise. write_pdf
 * removes it itself on every failure, this is for the process that is ending around it (see prerun in cleanup.h).
 * the final pdf is never touched */
void pdf_discard_partial(void);

#endif //EPUB2PDF_PDF_H
