//
// Created by jackisaac on 12/18/26.
//

#ifndef EPUB2PDF_CONVERT_H
#define EPUB2PDF_CONVERT_H

#include <stdbool.h>

/* turns the epub extracted in temp_epub_dir (see epub.h) into the pdf at pdf_path.
 * the work is split in two threads that run at the same time and talk through an ops queue: a new thread
 * renders the documents of the epub and sends what to draw (render_epub, see render.h), while the calling
 * thread receives it and writes the pdf as it comes (write_pdf, see pdf.h). the pdf is finished a moment
 * after the last document is rendered, and a failure on one side stops the other at once.
 * returns false, with no pdf written, if either side fails. the temp directory is left to the caller
 * (delete_epub_dir) */
bool convert_epub(const char *pdf_path);

#endif //EPUB2PDF_CONVERT_H
