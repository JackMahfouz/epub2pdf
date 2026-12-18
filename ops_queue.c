//
// Created by jackisaac on 12/18/26.
//
#include <ops_queue.h>
#include <errno.h>
#include <stdalign.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>
#include <time.h>

#define CACHE_LINE 64
#define HEADER_BYTES 8
#define SPINS_BEFORE_SLEEP 100
#define SLEEP_NS 50000

/* one message in the ring is this header followed by the payload */
typedef struct {
    uint32_t type;
    uint32_t len;
} header_t;

static_assert(sizeof(header_t) == HEADER_BYTES, "header_t has no padding");

struct ops_queue {
    /* each cursor is on a cache line of its own: the producer writes one and the consumer the other,
     * on a shared line they would keep taking it from each other.
     * cursors count the bytes ever sent / received, the place in the ring is the count modulo its size,
     * so (write - read) is what the queue holds and the unsigned arithmetic stays right when they wrap */
    alignas(CACHE_LINE) atomic_size_t write_pos;    /* written by the producer only */
    alignas(CACHE_LINE) atomic_size_t read_pos;     /* written by the consumer only */
    alignas(CACHE_LINE) atomic_bool aborted;
    size_t mask;                                    /* size of the ring minus 1, the size is a power of two */
    unsigned char *ring;
};

ops_queue_t *ops_queue_create(size_t capacity) {
    const size_t smallest = 2 * (OPS_MSG_MAX + HEADER_BYTES);
    if (capacity == 0) {
        capacity = OPS_QUEUE_DEFAULT_CAPACITY;
    }
    if (capacity < smallest) {
        capacity = smallest;
    }
    if (capacity > SIZE_MAX / 2 + 1) {
        errno = ENOMEM;
        return NULL;
    }

    size_t size = 1;
    while (size < capacity) {
        size <<= 1;
    }

    ops_queue_t *queue = aligned_alloc(CACHE_LINE, sizeof(*queue));
    if (!queue) {
        errno = ENOMEM;
        return NULL;
    }
    queue->ring = malloc(size);
    if (!queue->ring) {
        free(queue);
        errno = ENOMEM;
        return NULL;
    }

    atomic_init(&queue->write_pos, 0);
    atomic_init(&queue->read_pos, 0);
    atomic_init(&queue->aborted, false);
    queue->mask = size - 1;
    return queue;
}

void ops_queue_destroy(ops_queue_t *queue) {
    if (!queue) {
        return;
    }
    free(queue->ring);
    free(queue);
}

size_t ops_queue_capacity(const ops_queue_t *queue) {
    return queue->mask + 1;
}

/* a side that has to wait: first it gives the processor away, which is the cheap and quick way when the
 * other side is about to answer, then it sleeps a little so a long wait does not burn a core */
static void wait_a_little(unsigned *spins) {
    if (*spins < SPINS_BEFORE_SLEEP) {
        (*spins)++;
        thrd_yield();
        return;
    }
    const struct timespec nap = {.tv_sec = 0, .tv_nsec = SLEEP_NS};
    thrd_sleep(&nap, NULL);
}

/* copies n bytes to the ring from the place of the cursor pos, going round the end of the ring */
static void ring_write(ops_queue_t *queue, size_t pos, const void *data, size_t n) {
    if (n == 0) {
        return;
    }
    const size_t at = pos & queue->mask;
    const size_t first = n < queue->mask + 1 - at ? n : queue->mask + 1 - at;
    memcpy(queue->ring + at, data, first);
    memcpy(queue->ring, (const unsigned char *)data + first, n - first);
}

static void ring_read(const ops_queue_t *queue, size_t pos, void *data, size_t n) {
    if (n == 0) {
        return;
    }
    const size_t at = pos & queue->mask;
    const size_t first = n < queue->mask + 1 - at ? n : queue->mask + 1 - at;
    memcpy(data, queue->ring + at, first);
    memcpy((unsigned char *)data + first, queue->ring, n - first);
}

bool ops_queue_send(ops_queue_t *queue, uint32_t type, const void *payload, size_t len) {
    if (len > OPS_MSG_MAX || (len > 0 && payload == NULL)) {
        errno = EMSGSIZE;
        return false;
    }

    const size_t frame = HEADER_BYTES + len;
    const size_t size = queue->mask + 1;
    /* only this thread moves the write cursor, so it can read it without ordering */
    const size_t write = atomic_load_explicit(&queue->write_pos, memory_order_relaxed);

    unsigned spins = 0;
    for (;;) {
        if (atomic_load_explicit(&queue->aborted, memory_order_acquire)) {
            return false;
        }
        /* acquire: the consumer is done reading the bytes it gave back, so they can be written over */
        const size_t read = atomic_load_explicit(&queue->read_pos, memory_order_acquire);
        if (size - (write - read) >= frame) {
            break;
        }
        wait_a_little(&spins);
    }

    const header_t header = {.type = type, .len = (uint32_t)len};
    ring_write(queue, write, &header, HEADER_BYTES);
    ring_write(queue, write + HEADER_BYTES, payload, len);
    /* release: the consumer that sees the new cursor sees the whole message that was written before it */
    atomic_store_explicit(&queue->write_pos, write + frame, memory_order_release);
    return true;
}

bool ops_queue_receive(ops_queue_t *queue, uint32_t *type, void *buf, size_t cap, size_t *len) {
    const size_t read = atomic_load_explicit(&queue->read_pos, memory_order_relaxed);

    unsigned spins = 0;
    for (;;) {
        if (atomic_load_explicit(&queue->aborted, memory_order_acquire)) {
            return false;
        }
        /* the producer moves the cursor over whole messages, so anything past the read cursor is a complete one */
        if (atomic_load_explicit(&queue->write_pos, memory_order_acquire) != read) {
            break;
        }
        wait_a_little(&spins);
    }

    header_t header;
    ring_read(queue, read, &header, HEADER_BYTES);
    if (header.len > OPS_MSG_MAX || header.len > cap) {
        /* only a caller with a buffer that is too small gets here: the queue cannot go on, free the producer */
        ops_queue_abort(queue);
        errno = EMSGSIZE;
        return false;
    }
    ring_read(queue, read + HEADER_BYTES, buf, header.len);

    *type = header.type;
    *len = header.len;
    /* release: the producer that sees the new cursor may write over the bytes that were just read */
    atomic_store_explicit(&queue->read_pos, read + HEADER_BYTES + header.len, memory_order_release);
    return true;
}

void ops_queue_abort(ops_queue_t *queue) {
    atomic_store_explicit(&queue->aborted, true, memory_order_release);
}

bool ops_queue_aborted(const ops_queue_t *queue) {
    return atomic_load_explicit(&queue->aborted, memory_order_acquire);
}
