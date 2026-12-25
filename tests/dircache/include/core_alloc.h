/* tests/dircache: core allocations from the host (test_dircache.c) */
#ifndef __CORE_ALLOC_H__
#define __CORE_ALLOC_H__
#include <stddef.h>
#include <stdbool.h>
struct buflib_callbacks { int (*move_callback)(int, void *, void *); };
#define BUFLIB_CB_OK           0
#define BUFLIB_CB_CANNOT_MOVE  1
int core_alloc_ex(size_t size, struct buflib_callbacks *ops);
int core_free(int handle);
void *core_get_data(int handle);
void core_pin(int handle);
void core_unpin(int handle);
bool core_shrink(int handle, void *new_start, size_t new_size);
#endif
