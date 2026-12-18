//
// Created by jackisaac on 12/17/26.
//

#ifndef EPUB2PDF_RENDER_H
#define EPUB2PDF_RENDER_H

#include <stdbool.h>
#include <ops_queue.h>

/*
 * TODO:
 *  1- add an a function that accepts the path to the css file and maps the calls as hashtable ( the map can be separate to another module) [DONE] (css_map.h)
 *  2- add a function that accepts an xhtml file and add append to it inline the css styling from the css map, and images (a render function) [DONE]
 *  3- create a wrapper that knows what files should be rendered, when an html file is rendered it is removed from the temp and the map [DONE]
 *  4- an clean directory then will be found of group of html files. [DONE]
 *
 */

/* an xhtml file larger than this is refused */
#define RENDER_MAX_BYTES (64 * 1024 * 1024)

/* writes to out_path a copy of the xhtml file where every element carries the rules of the css map
 * that match it in its style attribute (the element's own style comes last, so it still wins),
 * and every <img> / svg <image> found in the epub is embedded as a base64 data: uri.
 * the <link rel="stylesheet"> tags are dropped, their rules are inlined. what the map cannot
 * express (see css_map.h) and references that point outside of temp_epub_dir are left as they are.
 * the parent directories of out_path are created. returns false, leaving no out_path, on failure */
bool render_xhtml(const char *xhtml_path, const char *out_path);

/* renders every xhtml file of the epub extracted in temp_epub_dir (see epub.h) to the queue, as the drawing
 * ops of draw_ops.h (nothing is written to disk): maps the css files, then for each file, in the natural order
 * of the paths, sends its ops (the text, its blocks, its style, its images) and removes it from the temp
 * directory and from the content map, and ends the stream with OP_END.
 * it is the producer of the queue: meant to run on its own thread, while another one receives the ops
 * (see write_pdf). the content map is loaded here, so a missing temp_epub_dir panics (see load_content_map).
 * the css and content maps are cleared before returning. returns false on failure, or if the queue was
 * aborted because the receiving side failed. the stream is then incomplete: the caller aborts the queue.
 * the temp directory is left to the caller (delete_epub_dir) */
bool render_epub(ops_queue_t *out);

#endif //EPUB2PDF_RENDER_H
