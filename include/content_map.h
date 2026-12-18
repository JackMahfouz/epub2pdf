//
// Created by jackisaac on 12/16/26.
//

#ifndef EPUB2PDF_CONTENT_MAP_H
#define EPUB2PDF_CONTENT_MAP_H

#include <stddef.h>

/* a chunk never holds more than this many files, nor more than this many bytes.
 * a file larger than the byte limit is itself chunked: it is served in consecutive
 * chunks of CONTENT_CHUNK_MAX_BYTES bytes (the last one holds the rest) */
#define CONTENT_CHUNK_MAX_ITEMS 16
#define CONTENT_CHUNK_MAX_BYTES ((size_t)1024 * 1024)

typedef enum {
    CONTENT_META,       /* META-INF/ (container.xml, ...)  */
    CONTENT_PACKAGE,    /* .opf package and .ncx navigation files */
    CONTENT_XHTML,      /* .xhtml, .html, .htm */
    CONTENT_CSS,        /* .css */
    CONTENT_IMAGE,      /* .jpg, .jpeg, .png, .gif, .svg, .webp */
    CONTENT_FONT,       /* .ttf, .otf, .woff, .woff2 */
    CONTENT_TYPE_COUNT
} content_type_t;

/* one file of the epub, items of the same type are chained through next.
 * data is NULL while the file is not in memory, otherwise it holds the length bytes found
 * at offset in the file, followed by a '\0' so text content can be used as a C string.
 * that is the whole file (offset 0, length == size) unless the file is larger than
 * CONTENT_CHUNK_MAX_BYTES, then it is the piece of the file served by the current chunk */
typedef struct content_item {
    struct content_item *next;
    unsigned char *data;
    size_t size;        /* size of the whole file */
    size_t offset;
    size_t length;
    char path[];
} content_item_t;

/* the run of count items starting at first that is currently in memory,
 * the chain goes on past the last item of the chunk, stop after count.
 * bytes is the sum of the length of the items */
typedef struct {
    content_item_t *first;
    size_t count;
    size_t bytes;
} content_chunk_t;

/* walks the extracted epub temp directory (temp_epub_dir, see epub.h) and maps every known
 * content type to the directory holding its files, a previously loaded map is cleared first.
 * the files of a type are chained, and so served by the chunks, in the natural order of their paths:
 * the numbers in the names are compared as numbers, "ch2.xhtml" comes before "ch10.xhtml".
 * temp_epub_dir must be set by create_epub_temp() before: if it is empty this panics, it
 * prints the reason, clears the map and exits the program with EXIT_FAILURE.
 * returns false, with nothing loaded, if the directory cannot be mapped */
bool load_content_map(void);

/* returns the directory holding all the files of this type (their closest common parent),
 * or NULL if the map is not loaded or the epub has no (more) file of this type.
 * the returned string is owned by the map and valid until clear_content_map() */
const char *lookup_content_path(content_type_t type);

/* releases the chunk currently in memory for this type, then loads the following one from disk.
 * files are packed into a chunk in order while they fit, a file that does not fit opens the next
 * chunk, and a file larger than CONTENT_CHUNK_MAX_BYTES is split across consecutive chunks.
 * returns false on failure (nothing stays loaded and the same chunk is retried on the next call).
 * on success *chunk is the new chunk, or NULL once every file of the type has been served.
 * the chunk is owned by the map, it is invalidated by the next call for the same type */
bool next_content_chunk(content_type_t type, const content_chunk_t **chunk);

/* the first file of this type, the others follow through next, nothing is loaded from disk.
 * NULL if the map is not loaded or the type has no file left */
const content_item_t *first_content_item(content_type_t type);

/* deletes the file from the temp directory and removes it from the map, whatever it has in memory
 * is released. the item must be one of this type, it is invalid after the call. safe to use while
 * walking a chunk: take item->next before removing, the chunk loses the item and the walk goes on.
 * if only the first pieces of a file larger than CONTENT_CHUNK_MAX_BYTES were served, the rest is skipped.
 * returns false, and keeps the file and the item, if the file cannot be deleted */
bool remove_content_item(content_type_t type, content_item_t *item);

/* releases the chunk currently in memory for this type, the position in the file list is kept */
void clear_content_chunk(content_type_t type);

/* releases every loaded chunk and the whole map, safe to call when nothing is loaded */
void clear_content_map(void);

#endif //EPUB2PDF_CONTENT_MAP_H
