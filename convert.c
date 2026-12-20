//
// Created by jackisaac on 12/18/26.
//
#include <convert.h>
#include <common/signal_ops.h>
#include <epub.h>
#include <ops_queue.h>
#include <pdf.h>
#include <render.h>
#include <stdio.h>
#include <threads.h>

typedef struct {
    ops_queue_t *queue;
    bool ok;
} render_job_t;

/* the producer: the content and css maps are only ever touched by this thread */
static int render_thread(void *arg) {
    render_job_t *job = arg;
    job->ok = render_epub(job->queue);
    if (!job->ok) {
        /* the other side waits for ops that will never come */
        ops_queue_abort(job->queue);
    }
    return 0;
}

static bool convert(const char *pdf_path, size_t queue_capacity) {
    /* load_content_map panics on an empty temp_epub_dir, which would end the process from the other
     * thread and leave the unfinished pdf behind, so it is refused before anything starts */
    if (temp_epub_dir[0] == '\0') {
        fprintf(stderr, "nothing to convert: the epub is not extracted (see create_epub_temp)\n");
        return false;
    }

    if (stop_requested()) {
        fprintf(stderr, "stopped by a signal before the conversion started\n");
        return false;
    }

    ops_queue_t *queue = ops_queue_create(queue_capacity);
    if (!queue) {
        perror("ops_queue_create");
        return false;
    }

    render_job_t job = {.queue = queue, .ok = false};
    thrd_t thread;
    if (thrd_create(&thread, render_thread, &job) != thrd_success) {
        fprintf(stderr, "cannot start the render thread\n");
        ops_queue_destroy(queue);
        return false;
    }

    /* the consumer, here: when it fails it aborts the queue itself, so the render thread is never left waiting */
    const bool pdf_ok = write_pdf(queue, pdf_path);

    thrd_join(thread, NULL);
    ops_queue_destroy(queue);
    return job.ok && pdf_ok;
}

bool convert_epub(const char *pdf_path) {
    return convert(pdf_path, OPS_QUEUE_DEFAULT_CAPACITY);
}
