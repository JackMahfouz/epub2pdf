#ifndef EPUB_H_
#define EPUB_H_
#endif

#define TEMPDIR "/tmp/"

static temp_epub_dir;

void create_epub_temp(const char* epub_file);

void extract_epub(const char* epub_path);

void get_content_map(
