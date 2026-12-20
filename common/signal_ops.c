//
// Created by jackisaac on 12/20/26.
//
#include <common/signal_ops.h>
#include <common/macros.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>

/* the handler may run on any thread, between any two instructions of it. all it does is one store to a lock
 * free atomic, which is allowed there, anything else (printf, free, opendir) is not */
static_assert(ATOMIC_INT_LOCK_FREE == 2, "the stop flag must be usable from a signal handler");
static atomic_int stop_sig = 0;

static const int stop_signals[] = {SIGINT, SIGTERM, SIGHUP};

static void on_stop_signal(int sig) {
    int none = 0;
    atomic_compare_exchange_strong(&stop_sig, &none, sig);
}

bool catch_stop_signals(void) {
    struct sigaction action = {.sa_handler = on_stop_signal};
    sigemptyset(&action.sa_mask);
    /* SA_RESETHAND: the second signal finds the default action. SA_RESTART: reads and writes that the signal
     * interrupts go on, the stop is noticed by the flag and not as a failure of a system call */
    action.sa_flags = SA_RESETHAND | SA_RESTART;

    for (size_t i = 0; i < ARRAY_LEN(stop_signals); i++) {
        if (sigaction(stop_signals[i], &action, NULL) != 0) {
            perror("sigaction");
            return false;
        }
    }
    return true;
}

bool stop_requested(void) {
    return atomic_load_explicit(&stop_sig, memory_order_relaxed) != 0;
}

int stop_signal(void) {
    return atomic_load_explicit(&stop_sig, memory_order_relaxed);
}
