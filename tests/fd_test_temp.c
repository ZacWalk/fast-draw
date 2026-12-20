#include "fd_test_temp.h"

#include "libdesktop/sys/listing.h"
#include "libdesktop/sys/path.h"
#include "libdesktop/sys/time.h"
#include "libdesktop/sys/transfer.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const char FD_TEST_FOLDER_PREFIX[] = "fast-draw-test-";
static const int64_t FD_TEST_STALE = INT64_C(24) * 60 * 60 * 10000000; /* a day, in sys's 100 ns unit */

static uint32_t temp_seq;
static bool swept;

/* The folders killed runs left in the temporary folder more than a day ago are removed: once a run, before its first
   folder is made. */
static void sweep_stale(const dd_allocator* alloc, dd_string temp)
{
	dd_arena scratch;
	dd_arena_init_growable(&scratch, alloc, 0);
	dd_pack pack = dd_pack_alloc(alloc);
	const dd_block* listing = NULL;
	dd_error error;
	memset(&error, 0, sizeof error);
	if (sys_listing_list(temp, false, &scratch, &pack, &listing, &error) == DD_OK)
	{
		size_t count = 0;
		const sys_entry* entries = sys_listing_entries(listing, &count);
		const int64_t cutoff = sys_utc_now() - FD_TEST_STALE;
		const size_t prefix = sizeof FD_TEST_FOLDER_PREFIX - 1;
		for (size_t i = 0; i < count; ++i)
		{
			const dd_string name = sys_listing_name(listing, &entries[i]);
			if (name.len <= prefix || memcmp(name.p, FD_TEST_FOLDER_PREFIX, prefix) != 0 ||
			    entries[i].modified == SYS_TIME_UNSET || entries[i].modified > cutoff)
			{
				continue;
			}
			char path[FD_TEST_PATH_MAX];
			const int n = snprintf(path, sizeof path, "%.*s/%.*s", (int)temp.len, (const char*)temp.p, (int)name.len,
			                       (const char*)name.p);
			if (n <= 0 || (size_t)n >= sizeof path)
			{
				continue;
			}
			const dd_string paths[] = {dd_string_make((const uint8_t*)path, (size_t)n)};
			sys_transfer_result result;
			memset(&result, 0, sizeof result);
			(void)sys_delete_items(dd_view_string_make(paths, 1), SYS_DELETE_PERMANENT, NULL, &scratch, &result,
			                       &error);
		}
		dd_block_free(listing, alloc);
	}
	dd_arena_free(&scratch);
}

bool fd_test_temp_init(dd_test* t, fd_test_temp* tmp)
{
	uint8_t base_buf[1024];
	dd_string base = {NULL, 0};
	dd_error error;
	memset(tmp, 0, sizeof *tmp);
	tmp->alloc = t->alloc;
	memset(&error, 0, sizeof error);
	if (!DD_EXPECT_OK(t, sys_folder_path(SYS_FOLDER_TEMP, dd_slice_u8_make(base_buf, sizeof base_buf), &base, &error)))
	{
		return false;
	}
	if (!swept)
	{
		swept = true;
		sweep_stale(t->alloc, base);
	}
	temp_seq += 1;
	const uint64_t stamp = sys_monotonic_ns();
	const int n = snprintf(tmp->root, sizeof tmp->root, "%.*s/%s%" PRIu64 "-%" PRIu32, (int)base.len,
	                       (const char*)base.p, FD_TEST_FOLDER_PREFIX, stamp, temp_seq);
	if (n <= 0 || (size_t)n >= sizeof tmp->root)
	{
		DD_EXPECT(t, false);
		return false;
	}
	tmp->root_len = (size_t)n;
	if (!DD_EXPECT_OK(t, sys_dir_create(dd_string_make((const uint8_t*)tmp->root, tmp->root_len), &error)))
	{
		return false;
	}
	tmp->files = (char (*)[FD_TEST_PATH_MAX])dd_alloc(t->alloc, FD_TEST_TEMP_MAX * sizeof *tmp->files);
	if (!DD_EXPECT(t, tmp->files != NULL))
	{
		dd_error ignored;
		(void)sys_dir_remove(dd_string_make((const uint8_t*)tmp->root, tmp->root_len), &ignored);
		return false;
	}
	tmp->made = true;
	return true;
}

dd_string fd_test_temp_path(fd_test_temp* tmp, const char* ext, char out[FD_TEST_PATH_MAX])
{
	tmp->next_id += 1;
	const int n = snprintf(out, FD_TEST_PATH_MAX, "%s/item-%" PRIu32 "%s", tmp->root, tmp->next_id,
	                       ext != NULL ? ext : "");
	if (n <= 0 || (size_t)n >= FD_TEST_PATH_MAX)
	{
		out[0] = 0;
		return dd_string_make(NULL, 0);
	}
	if (tmp->files != NULL && tmp->file_count < (uint32_t)FD_TEST_TEMP_MAX)
	{
		memcpy(tmp->files[tmp->file_count], out, (size_t)n + 1);
		tmp->file_count += 1;
	}
	return dd_string_make((const uint8_t*)out, (size_t)n);
}

void fd_test_temp_cleanup(fd_test_temp* tmp)
{
	if (!tmp->made)
	{
		return;
	}
	for (uint32_t i = 0; i < tmp->file_count; ++i)
	{
		dd_error ignored;
		(void)sys_path_delete(dd_string_cstr(tmp->files[i]), &ignored);
	}
	if (tmp->files != NULL)
	{
		dd_free(tmp->alloc, tmp->files, FD_TEST_TEMP_MAX * sizeof *tmp->files);
		tmp->files = NULL;
	}
	dd_error ignored;
	(void)sys_dir_remove(dd_string_make((const uint8_t*)tmp->root, tmp->root_len), &ignored);
	tmp->made = false;
}
