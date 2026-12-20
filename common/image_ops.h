//
// Created by jackisaac on 12/17/26.
//
// private: shared by the sources of this program, it is not part of the public API in include/
//

#ifndef EPUB2PDF_COMMON_IMAGE_OPS_H
#define EPUB2PDF_COMMON_IMAGE_OPS_H

#include <common/html_ops.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* the mime type of an image from the extension of its path (jpg, jpeg, png, gif, svg, webp),
 * NULL for anything else */
const char *image_mime(const char *path);

/* finds the image the attribute points at: false if it is not one we use, an external or data:
 * uri, an unknown type, a file that is not there, or a path that leaves temp_epub_dir.
 * the reference is relative to src_path, the xhtml file that holds it (or to the epub root when it
 * starts with '/'). on success path (of cap bytes) holds the full path of the regular file and
 * *mime its mime type */
bool resolve_image(const char *src_path, const attr_t *attr, char *path, size_t cap, const char **mime);

/* resolve_image, then opens the file: NULL if it fails. the caller closes the file */
FILE *open_image(const char *src_path, const attr_t *attr, const char **mime);

#endif //EPUB2PDF_COMMON_IMAGE_OPS_H
