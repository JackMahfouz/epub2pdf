//
// Created by jackisaac on 12/20/26.
//
#include <cleanup.h>
#include <common/signal_ops.h>
#include <content_map.h>
#include <css_map.h>
#include <epub.h>
#include <pdf.h>
#include <stdio.h>
#include <stdlib.h>

/* runs once, when the process ends. the file work is safe on any thread. the two maps are used by the render
 * thread only, and exit() is only called by that thread (the panic of the content map) or by main after
 * convert_epub has joined it, so nothing is using them while they are cleared here. it can run even if
 * nothing was loaded, every function it calls does nothing then */
static void cleanup(void) {
    /* the file the pdf thread is writing first, it is the one a running process can still be changing */
    pdf_discard_partial();

    clear_css_map();
    clear_content_map();

    if (clean_epub_dir[0] != '\0' && !delete_clean_dir()) {
        fprintf(stderr, "could not delete the clean dir %s\n", clean_epub_dir);
    }
    if (temp_epub_dir[0] != '\0' && !delete_epub_dir()) {
        fprintf(stderr, "could not delete the temp dir %s\n", temp_epub_dir);
    }
}

bool prerun(void) {
    if (atexit(cleanup) != 0) {
        fprintf(stderr, "cannot register the cleanup of the program\n");
        return false;
    }
    return catch_stop_signals();
}
