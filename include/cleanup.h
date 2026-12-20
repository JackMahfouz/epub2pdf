//
// Created by jackisaac on 12/20/26.
//

#ifndef EPUB2PDF_CLEANUP_H
#define EPUB2PDF_CLEANUP_H

#include <stdbool.h>

/* the first thing main does, before anything is created. it sets up what runs when the program is over:
 *  - a cleanup that runs after main returns, and also when the program ends through exit() from anywhere
 *    (a panic of the content map, for example), so a failure does not leave anything behind. it removes
 *      the .part pdf being written (pdf_discard_partial, the finished pdf is the result and stays),
 *      the css map and the content map (memory that is kept between calls), and
 *      the epub temp directory and the clean directory (delete_epub_dir, delete_clean_dir, see epub.h).
 *    everything else the program allocates is released by the function that allocated it, on every path.
 *  - SIGINT, SIGTERM and SIGHUP are turned into a request to stop (see catch_stop_signals in
 *    common/signal_ops.h), so Ctrl-C or kill end the work cleanly and the cleanup runs too.
 * what cannot be cleaned up is the process killed without a chance to run anything: SIGKILL, a crash,
 * a second signal, abort() or _exit().
 * returns false if this could not be set up, then the cleanup is not guaranteed and the program should not go on */
bool prerun(void);

#endif //EPUB2PDF_CLEANUP_H
