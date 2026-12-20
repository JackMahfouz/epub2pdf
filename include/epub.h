#ifndef EPUB_H_
#define EPUB_H_

#define TEMPDIR "/tmp/"
#define CLEAN_SUFFIX "_clean"

#include <limits.h>
#include <stddef.h>

/* defined once in epub.c, so every file of the program shares the same path */
extern char temp_epub_dir[PATH_MAX];

/* "<temp_epub_dir>_clean", receives the rendered xhtml files, set by create_clean_dir */
extern char clean_epub_dir[PATH_MAX];

bool create_epub_temp(char* epub_file);

bool extract_epub(const char* epub_path);

/* removes temp_epub_dir with everything in it, and forgets its path (it is "" afterwards).
 * returns false, doing nothing, if there is no temp dir: it was never created, or is already deleted.
 * it is also false if the removal fails, then the path is kept */
bool delete_epub_dir(void);

/* creates clean_epub_dir next to the epub temp directory, temp_epub_dir must be set */
bool create_clean_dir(void);

/* removes clean_epub_dir like delete_epub_dir does the epub temp directory */
bool delete_clean_dir(void);

/* creates every missing parent directory of full_path, returns 0 on success */
int ensure_parent_dirs(const char *full_path);

/* reads a whole regular file of at most max_size bytes into a malloc'd buffer followed by a '\0'
 * (not counted in *size), returns NULL on failure */
char *read_epub_file(const char *path, size_t max_size, size_t *size);

#endif
