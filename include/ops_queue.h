//
// Created by jackisaac on 12/18/26.
//

#ifndef EPUB2PDF_OPS_QUEUE_H
#define EPUB2PDF_OPS_QUEUE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* a message with a payload larger than this is refused */
#define OPS_MSG_MAX 8192

#define OPS_QUEUE_DEFAULT_CAPACITY (256 * 1024)

/* a bounded queue of messages between ONE producer thread and ONE consumer thread, in the same process.
 * it is a ring buffer with two cursors, both only ever grow: the producer owns the write cursor and the
 * consumer owns the read cursor, each one only reads the cursor of the other. so there is no lock on the
 * data path: nothing is ever held while the other side works, and a side that is slow can never stop the
 * other from making progress except by the queue being full (producer) or empty (consumer).
 * when it has to wait, a side yields the processor for a while, then sleeps in short steps
 * a message is a type (what the program makes of it) and a payload of up to OPS_MSG_MAX bytes, they are
 * received in the order they were sent. the queue does not look at the type */
typedef struct ops_queue ops_queue_t;

/* capacity is the size of the ring in bytes (every message takes its payload plus 8 bytes of header),
 * it is raised to a power of two and to what holds a few messages of the largest size, 0 is the default.
 * returns NULL, with errno set, if the memory runs out */
ops_queue_t *ops_queue_create(size_t capacity);

/* releases the queue, both sides must be done with it: join the thread of the other side first */
void ops_queue_destroy(ops_queue_t *queue);

/* the capacity of the ring in bytes, what ops_queue_create made of the one asked for */
size_t ops_queue_capacity(const ops_queue_t *queue);

/* copies the message in the queue, waits while there is no room for it. producer side only.
 * returns false, nothing sent, if the queue was aborted (the consumer gave up, stop producing)
 * or if len is over OPS_MSG_MAX (errno EMSGSIZE) */
bool ops_queue_send(ops_queue_t *queue, uint32_t type, const void *payload, size_t len);

/* takes the oldest message out of the queue and waits while there is none. consumer side only.
 * the payload is copied to buf, which must hold OPS_MSG_MAX bytes unless the sender is known to send less,
 * its length is *len. returns false if the queue was aborted, whatever is still in it is dropped */
bool ops_queue_receive(ops_queue_t *queue, uint32_t *type, void *buf, size_t cap, size_t *len);

/* the stream is broken: every waiting or later send and receive, on both sides, returns false.
 * callable from any thread, any number of times. a producer that fails calls it, and so does a consumer
 * that fails, so the other side is never left waiting. a stream that went well is ended by a message of
 * the protocol (see draw_ops.h) instead */
void ops_queue_abort(ops_queue_t *queue);

bool ops_queue_aborted(const ops_queue_t *queue);

#endif //EPUB2PDF_OPS_QUEUE_H
