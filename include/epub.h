#ifndef EPUB_H_
#define EPUB_H_

#define TEMPDIR "/tmp/"

#include <stdbool.h>
#include <limits.h>

/* defined once in epub.c, so every file of the program shares the same path */
extern char temp_epub_dir[PATH_MAX];

bool create_epub_temp(char* epub_file);

bool extract_epub(const char* epub_path);

void get_content_map();

bool delete_epub_dir();

#endif
