/*
 * file is owned by ShazaJack foundation of free software
 * the aim of this application is to convert epub file to pdf files on linux machine
 */

#include <stdio.h>
#include <unistd.h>

#include "epub.h"

int main(int argc, char* argv[]) {
	//TODO
	//	1- create a temp dir in the /tmp directory in linux with the name of the epub file [DONE]
	//	2- use the chdir system call to make the active dir /tmp/{epub_name}/ [DONE]
	//	3- decompress the the epub file [DONE]
	//	4- etrate over the epub file and parse it aginst the css files and images to build inline css inside the xhtml file, and embedded images
	//	5- write each page to pdf file inside the temp directory
	//	6- return to the path the proccess initiated from
	//	7- stream the temp pdf to actual pdf file on disk

	printf("arg count %d\n", argc);
	if (argc > 1) {
		printf("usage: extract_epub dir\n");
		char* epub_path = argv[1];
		printf("epub_path %s\n", epub_path);
		if (create_epub_temp(epub_path)) {
			printf("epub temp created\n");
			if (extract_epub(epub_path)) {
				printf("epub extracted\n");
				return 0;
			}
			printf("failed to extract\n");
			delete_epub_dir();
			return -1;
		}
		printf("Failed to create temp epub dir\n");
		return -1;
	}
	return 0;
}
