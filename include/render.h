//
// Created by jackisaac on 12/17/26.
//

#ifndef EPUB2PDF_RENDER_H
#define EPUB2PDF_RENDER_H

#include <stdbool.h>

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

/* renders every xhtml file of the epub extracted in temp_epub_dir (see epub.h): maps the css files,
 * writes each rendered file to the same relative path inside clean_epub_dir, and once a file is
 * rendered it is removed from the temp directory and from the content map.
 * the content map is loaded here, so a missing temp_epub_dir panics (see load_content_map).
 * the css and content maps are cleared before returning. on failure the clean directory is deleted
 * and false is returned, the temp directory is left to the caller (delete_epub_dir) */
bool render_epub(void);

#endif //EPUB2PDF_RENDER_H
