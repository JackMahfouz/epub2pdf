/*
 * file is owned by ShazaJack foundation of free software
 * the aim of this application is to convert epub file to pdf files on linux machine
 */

#include "epub.h"
#include "pdf.h"

int main(argc, argv) {
	//TODO
	//	1- create a temp dir in the /tmp directory in linux with the name of the epub file
	//	2- use the chdir system call to make the active dir /tmp/{epub_name}/
	//	3- decompress the the epub file
	//	4- etrate over the epub file and parse it aginst the css files and images to build inline css inside the xhtml file, and embedded images
	//	5- write each page to pdf file inside the temp directory
	//	6- return to the path the proccess initiated from
	//	7- stream the temp pdf to actual pdf file on disk
	return 0;
}
