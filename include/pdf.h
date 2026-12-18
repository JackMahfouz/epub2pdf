//
// Created by jackisaac on 12/18/26.
//

#ifndef EPUB2PDF_PDF_H
#define EPUB2PDF_PDF_H

#include <stdbool.h>

//TODO:
// 1- accept a file path to write the pdf to [DONE]
// 2- read the files rendered by the render function as stream [DONE]
// 3- save this stream to the pdf file. [DONE]

// NOTE: AFTER all TODOs are DONE /plan the IMPORTANT section.


// IMPORTANT: change the behavior of the render file so instead of saving the rendered html to a file, it should only
// write the intensions, and keep a cursor to track the place for reading. it then streams the rendered text to the pdf
// where the stream is saved to a disk file. both processes should work on parallel communicating. use a look free queue
// message passing (streaming)

/* the files are read in blocks of this many bytes, a file is never held in memory as a whole */
#define PDF_READ_BLOCK (16 * 1024)

/* writes to pdf_path a pdf (1.4) made of the files that render_epub put in clean_epub_dir (see epub.h).
 * every file is read as a stream, block by block, and its text is written to the pdf as it is read:
 * the markup is dropped, the head of the document is not drawn, paragraphs and headings are separated,
 * lines are wrapped to the page and a new file always starts on a new page.
 * the files are taken in path order, numbers inside the names compare as numbers (ch2 before ch10).
 * it is a text only pdf: the images, the fonts and the layout of the css are not drawn yet, and the text is
 * written in Helvetica (WinAnsi) so a character outside of the Latin alphabets is written as '?'.
 * clean_epub_dir is left as it is, deleting it is up to the caller (delete_clean_dir).
 * the pdf is written next to pdf_path and renamed over it when it is complete, so an existing pdf_path
 * survives a failure. returns false, with no pdf written, on failure and if there is no text at all */
bool write_pdf(const char *pdf_path);

#endif //EPUB2PDF_PDF_H
