#ifndef CHIP_TEST_H
#define CHIP_TEST_H

#include <stddef.h>

/* Runs the file's tests in the memory given and shows and logs what the
 * video chip got right; 1 when USB ended it, less than 0 on errors. */
int chip_test_run(const char *path, void *memory, size_t size);

#endif
