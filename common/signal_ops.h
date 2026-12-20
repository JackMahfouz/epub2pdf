//
// Created by jackisaac on 12/20/26.
//
// private: shared by the sources of this program, it is not part of the public API in include/
//

#ifndef EPUB2PDF_COMMON_SIGNAL_OPS_H
#define EPUB2PDF_COMMON_SIGNAL_OPS_H

/* makes SIGINT, SIGTERM and SIGHUP (Ctrl-C, kill, the terminal closing) ask the program to stop instead of
 * ending it on the spot, so it can still clean up (see prerun in cleanup.h): the signal only sets a flag, and
 * the loops that can take long look at it with stop_requested() and fail. the handler stays in place for the
 * first signal only, a second one ends the process at once, for when the clean stop itself is stuck.
 * returns false if a handler cannot be installed */
bool catch_stop_signals(void);

/* true once one of the signals above was received. safe to call from any thread, and cheap enough
 * to be asked for every message or file */
bool stop_requested(void);

/* the number of the signal that asked to stop, 0 if none did */
int stop_signal(void);

#endif //EPUB2PDF_COMMON_SIGNAL_OPS_H
