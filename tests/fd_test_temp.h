/* Temp folder helper for fast-draw's C tests: creates one folder under the system temp folder and removes
   every file made in it when the test finishes. The first folder of a run first removes those that killed runs left
   there more than a day ago. */

#ifndef FAST_DRAW_TEST_TEMP_H
#define FAST_DRAW_TEST_TEMP_H

#include "dd.h"
#include "dd_test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum
{
	FD_TEST_TEMP_MAX = 64,
	FD_TEST_PATH_MAX = 2048
};

typedef struct fd_test_temp
{
	const dd_allocator* alloc;
	char root[FD_TEST_PATH_MAX];
	size_t root_len;
	char (*files)[FD_TEST_PATH_MAX];
	uint32_t file_count;
	uint32_t next_id;
	bool made;
} fd_test_temp;

bool fd_test_temp_init(dd_test* t, fd_test_temp* tmp);
dd_string fd_test_temp_path(fd_test_temp* tmp, const char* ext, char out[FD_TEST_PATH_MAX]);
void fd_test_temp_cleanup(fd_test_temp* tmp);

#endif
