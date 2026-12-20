/*
 * file is owned by ShazaJack foundation of free software
 * the aim of this application is to convert epub file to pdf files on linux machine
 */

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include "cleanup.h"
#include "common/signal_ops.h"
#include "convert.h"
#include "epub.h"

/* true when both paths name the same existing file, the pdf is written over its path at the end,
 * so a pdf path that is the epub itself would destroy the book */
static bool same_file(const char* a, const char* b) {
	struct stat sa, sb;
	return stat(a, &sa) == 0 && stat(b, &sb) == 0 && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

/* the whole job: epub_path -> temp dir -> pdf_path, returns true if the pdf was written.
 * the temp dir is not removed here: whatever the result is, and however the program ends, the cleanup
 * set up by prerun does it */
static bool convert_file(char* epub_path, const char* pdf_path) {
	struct stat st;
	if (stat(epub_path, &st) != 0 || !S_ISREG(st.st_mode)) {
		fprintf(stderr, "cannot read the epub file %s\n", epub_path);
		return false;
	}
	if (same_file(epub_path, pdf_path)) {
		fprintf(stderr, "the pdf path is the epub file itself: %s\n", pdf_path);
		return false;
	}

	if (!create_epub_temp(epub_path)) {
		fprintf(stderr, "failed to create temp epub dir\n");
		return false;
	}

	if (!extract_epub(epub_path)) {
		fprintf(stderr, "failed to extract %s\n", epub_path);
		return false;
	}
	if (!convert_epub(pdf_path)) {
		fprintf(stderr, "failed to convert %s to %s\n", epub_path, pdf_path);
		return false;
	}
	return true;
}

int main(int argc, char* argv[]) {
	//TODO
	//	1- create a temp dir in the /tmp directory in linux with the name of the epub file [DONE]
	//	2- use the chdir system call to make the active dir /tmp/{epub_name}/ [DONE]
	//	3- decompress the the epub file [DONE]
	//	4- etrate over the epub file and parse it aginst the css files and images to build inline css inside the xhtml file, and embedded images [DONE]
	//	5- write each page to pdf file inside the temp directory [DONE]
	//	6- return to the path the proccess initiated from [DONE]
	//	7- stream the temp pdf to actual pdf file on disk [DONE]
	//	8- clean everything the program created, after main and even if it failed [DONE] (prerun, see cleanup.h)
	//
	//	4 to 7 run as one pipeline now (convert_epub, see convert.h): render streams what to draw to the pdf writer
	//	through a queue, and the pdf is written straight to a .part file next to pdf_path, which is renamed to
	//	pdf_path when the last page is done. so no page and no temp pdf are written to the temp dir.
	//	nothing calls chdir (2 and 6 are not needed), the process stays where it was started and a relative
	//	epub_path or pdf_path is relative to that directory

	if (!prerun()) {
		return EXIT_FAILURE;
	}

	if (argc != 3) {
		fprintf(stderr, "usage: %s <epub_path> <pdf_path>\n", argc > 0 ? argv[0] : "epub2pdf");
		return EXIT_FAILURE;
	}

	if (convert_file(argv[1], argv[2])) {
		return EXIT_SUCCESS;
	}
	if (stop_requested()) {
		/* what the shell reports for a program ended by that signal */
		return 128 + stop_signal();
	}
	return EXIT_FAILURE;
}
