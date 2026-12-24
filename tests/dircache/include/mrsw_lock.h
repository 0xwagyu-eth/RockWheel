/* tests/dircache: the file system's lock counts its holders, for the test to
   know that none has it */
#ifndef MRSW_LOCK_H
#define MRSW_LOCK_H
struct mrsw_lock { int count; };
extern int locks_held;
static inline void mrsw_init(struct mrsw_lock *l) { l->count = 0; }
static inline void mrsw_read_acquire(struct mrsw_lock *l)
    { l->count++; locks_held++; }
static inline void mrsw_read_release(struct mrsw_lock *l)
    { l->count--; locks_held--; }
static inline void mrsw_write_acquire(struct mrsw_lock *l)
    { l->count++; locks_held++; }
static inline void mrsw_write_release(struct mrsw_lock *l)
    { l->count--; locks_held--; }
#endif
