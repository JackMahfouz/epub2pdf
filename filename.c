#include <stdio.h>
#include <libgen.h>

int main(int argc,char* argv[]) {
	if(argc < 2) {
		return -1;
	}
	for(int i=1; i<argc; i++) {
		printf("filename is: %s\n", basename(argv[i]));
	}
	return 0;
}

