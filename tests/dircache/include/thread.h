/* tests/dircache: one thread, dircache.c's, run whole when it is waited for
   (test_dircache.c); its yields let the test change files under the scan */
#ifndef THREAD_H
#define THREAD_H
#include <stddef.h>
#include "mutex.h"
#define DEFAULT_STACK_SIZE 0x400
unsigned int create_thread(void (*function)(void), void *stack,
                           size_t stack_size, unsigned int flags,
                           const char *name);
void thread_wait(unsigned int id);
void yield(void);
#endif
