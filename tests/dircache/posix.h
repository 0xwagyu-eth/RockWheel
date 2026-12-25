/* The host's own files and processes for test_dircache.c, whose open() and
   the rest are the file system's under test. */
#ifndef DIRCACHE_POSIX_H
#define DIRCACHE_POSIX_H
#include <stddef.h>
#include <stdint.h>
int posix_create(const char *path, uint64_t size); /* all holes */
long posix_pwrite(int fd, const void *p, size_t n, uint64_t at);
void posix_close(int fd);
/* f(arg)'s result, 0 to 100, from a process of its own; 101 if it died */
int posix_in_child(int (*f)(int), int arg);
#endif
