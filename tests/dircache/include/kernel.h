/* tests/dircache: tools/fstest's kernel.h with the queue and the wait
   dircache.c uses (test_dircache.c) */
#ifndef KERNEL_H
#define KERNEL_H
#include <stdint.h>
#include "system.h"
#include "mutex.h"
#include "mrsw_lock.h"
extern volatile long current_tick;

#define TIMEOUT_NOBLOCK 0
#define SYS_TIMEOUT     (-1)

struct queue_event { long id; intptr_t data; };
struct event_queue { struct queue_event events[16]; int count; };
#define QPEEK_FILTER1(id) (id)

void queue_init(struct event_queue *q, bool register_queue);
void queue_wait_w_tmo(struct event_queue *q, struct queue_event *ev, int ticks);
void queue_post(struct event_queue *q, long id, intptr_t data);
bool queue_peek_ex(struct event_queue *q, struct queue_event *ev,
                   unsigned int flags, long id);
void sleep(unsigned int ticks);
#define trigger_cpu_boost() do { } while (0)
#endif
