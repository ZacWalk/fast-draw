/* fast-draw's file jobs: the drawings read and written off the UI thread (dd's docs/threads.md). A job waits in a ring
   of records, in the order asked for, which a strand on a pool of fast-draw's own does one at a time. The strand's
   task names its record by slot and id, marks it working, does it, marks it done and posts FDA_TOKEN_JOB_DONE to the
   canvas, which takes the done jobs in order and applies them on the UI thread (app.c). The lock guards the ring and
   the phases; a record's doc, status and words are the worker's while it works, and the UI thread's before and
   after. */

#include "fd_app.h"

#include <stdio.h>
#include <string.h>

/* A task's payload: the record it is for, which a record since taken no longer matches. */
typedef struct job_ticket
{
	uint32_t slot;
	uint64_t id;
} job_ticket;

_Static_assert(sizeof(job_ticket) <= SYS_TASK_PAYLOAD, "a job's ticket is a task's payload");

static void lock(fda_jobs* jobs)
{
	sys_mutex_lock_exclusive(&jobs->lock);
}

static void unlock(fda_jobs* jobs)
{
	sys_mutex_unlock_exclusive(&jobs->lock);
}

/* The record n after the oldest. */
static fda_job* record_at(fda_jobs* jobs, uint32_t n)
{
	return &jobs->records[(jobs->first + n) % (uint32_t)FDA_JOBS];
}

static void do_job(fda_job* job, const dd_allocator* alloc)
{
	const dd_string path = dd_string_make(job->path, job->path_len);
	if (job->kind == FDA_JOB_OPEN)
	{
		job->status = fd_document_load(job->doc, path, &job->error);
	}
	else if (job->kind == FDA_JOB_SAVE)
	{
		job->status = fd_document_save(job->doc, path, &job->error);
	}
	else
	{
		/* The labels are set by the system's text engine, made for the export: the window's is the loop's alone. */
		draw_text_host text;
		job->status = fd_text_host_create(alloc, &text, &job->error);
		if (job->status == DD_OK)
		{
			job->status = fd_export_png(job->doc, path, FD_EXPORT_DPI, &text, alloc, &job->error);
			fd_text_host_destroy(&text, alloc);
		}
	}
}

static void set_phase(fda_jobs* jobs, fda_job* job, fda_job_phase phase)
{
	lock(jobs);
	job->phase = phase;
	unlock(jobs);
}

static void wake(fda_jobs* jobs)
{
	if (jobs->wake != NULL)
	{
		(void)pf_post(jobs->wake, FDA_TOKEN_JOB_DONE, 0, dd_view_u8_make(NULL, 0));
	}
}

/* The strand's task, on the pool's thread. */
static void job_run(void* ctx, dd_view_u8 payload)
{
	fda_jobs* jobs = (fda_jobs*)ctx;
	job_ticket ticket;
	if (payload.len != sizeof ticket)
	{
		return;
	}
	memcpy(&ticket, payload.p, sizeof ticket);
	fda_job* job = &jobs->records[ticket.slot % (uint32_t)FDA_JOBS];
	lock(jobs);
	const bool mine = job->id == ticket.id && job->phase == FDA_JOB_WAITING;
	if (mine)
	{
		job->phase = FDA_JOB_WORKING;
	}
	unlock(jobs);
	if (!mine)
	{
		return;
	}
	do_job(job, jobs->alloc);
	set_phase(jobs, job, FDA_JOB_DONE);
	wake(jobs);
}

dd_status fda_jobs_start(fda_jobs* jobs, ui_view* wake_view, const dd_allocator* alloc, dd_error* error)
{
	jobs->wake = wake_view;
	jobs->alloc = alloc;
	sys_tasks_config config;
	memset(&config, 0, sizeof config);
	config.threads = 1;
	config.max_strands = 1;
	dd_status status = sys_tasks_create(&config, alloc, &jobs->tasks, error);
	if (status != DD_OK)
	{
		jobs->tasks = NULL;
		return status;
	}
	const sys_task_slice items = {jobs->items, FDA_JOBS};
	sys_queue_init(&jobs->queue, jobs->tasks, items);
	jobs->queues[0] = &jobs->queue;
	const sys_queue_list queues = {jobs->queues, 1};
	sys_strand_options options;
	memset(&options, 0, sizeof options);
	options.priority = SYS_PRIORITY_INTERACTIVE;
	options.max_concurrency = 1;
	status = sys_strand_start(jobs->tasks, queues, &options, &jobs->strand);
	if (status != DD_OK)
	{
		sys_tasks_destroy(jobs->tasks, alloc);
		jobs->tasks = NULL;
		return dd_fail(error, status, dd_string_cstr("the strand that reads and writes files could not start"));
	}
	return DD_OK;
}

void fda_jobs_stop(fda_jobs* jobs)
{
	if (jobs->tasks != NULL)
	{
		sys_strand_stop(&jobs->strand);
		sys_tasks_destroy(jobs->tasks, jobs->alloc);
		jobs->tasks = NULL;
	}
	jobs->wake = NULL;
	for (uint32_t i = 0; i < jobs->count; ++i)
	{
		fda_job* job = record_at(jobs, i);
		if (job->phase != FDA_JOB_WAITING)
		{
			continue;
		}
		if (job->kind == FDA_JOB_OPEN)
		{
			job->status = dd_fail(&job->error, DD_CANCELLED, dd_string_cstr("fast-draw is closing"));
		}
		else
		{
			do_job(job, jobs->alloc);
		}
		set_phase(jobs, job, FDA_JOB_DONE);
	}
}

dd_status fda_jobs_submit(fda_jobs* jobs, const fda_job* job, dd_error* error)
{
	if (job->doc == NULL || job->path_len == 0 || job->path_len > (uint32_t)FD_PATH_TEXT ||
	    (job->kind != FDA_JOB_OPEN && job->kind != FDA_JOB_SAVE && job->kind != FDA_JOB_EXPORT))
	{
		fd_document_destroy(job->doc);
		return dd_fail(error, DD_INVALID_ARGUMENT, dd_string_cstr("the job names no file"));
	}
	lock(jobs);
	if (jobs->count >= (uint32_t)FDA_JOBS)
	{
		unlock(jobs);
		fd_document_destroy(job->doc);
		return dd_fail(error, DD_LIMIT,
		               dd_string_cstr("too many files are being read or written: wait for one to finish"));
	}
	const uint32_t slot = (jobs->first + jobs->count) % (uint32_t)FDA_JOBS;
	fda_job* record = &jobs->records[slot];
	*record = *job;
	record->id = ++jobs->next_id;
	record->phase = FDA_JOB_WAITING;
	record->status = DD_OK;
	memset(&record->error, 0, sizeof record->error);
	jobs->count += 1;
	const job_ticket ticket = {slot, record->id};
	unlock(jobs);

	if (jobs->tasks == NULL)
	{
		do_job(record, jobs->alloc);
		set_phase(jobs, record, FDA_JOB_DONE);
		wake(jobs);
		return DD_OK;
	}
	const dd_status posted = sys_queue_post(&jobs->queue, job_run, jobs,
	                                        dd_view_u8_make((const uint8_t*)&ticket, sizeof ticket));
	if (posted != DD_OK)
	{
		/* Only this thread adds and takes records: the one refused is still the newest. */
		lock(jobs);
		jobs->count -= 1;
		memset(record, 0, sizeof *record);
		unlock(jobs);
		fd_document_destroy(job->doc);
		return dd_fail(error, posted, dd_string_cstr("the file could not be queued"));
	}
	return DD_OK;
}

bool fda_jobs_take(fda_jobs* jobs, fda_job* out)
{
	bool taken = false;
	lock(jobs);
	if (jobs->count != 0)
	{
		fda_job* oldest = &jobs->records[jobs->first];
		if (oldest->phase == FDA_JOB_DONE)
		{
			*out = *oldest;
			memset(oldest, 0, sizeof *oldest);
			jobs->first = (jobs->first + 1) % (uint32_t)FDA_JOBS;
			jobs->count -= 1;
			taken = true;
		}
	}
	unlock(jobs);
	return taken;
}

uint32_t fda_jobs_pending(fda_jobs* jobs)
{
	lock(jobs);
	const uint32_t count = jobs->count;
	unlock(jobs);
	return count;
}

uint32_t fda_jobs_opening(fda_jobs* jobs)
{
	uint32_t opening = 0;
	lock(jobs);
	for (uint32_t i = 0; i < jobs->count; ++i)
	{
		if (record_at(jobs, i)->kind == FDA_JOB_OPEN)
		{
			opening += 1;
		}
	}
	unlock(jobs);
	return opening;
}

bool fda_jobs_saving(fda_jobs* jobs, uint64_t key)
{
	bool saving = false;
	lock(jobs);
	for (uint32_t i = 0; i < jobs->count; ++i)
	{
		const fda_job* job = record_at(jobs, i);
		if (job->kind == FDA_JOB_SAVE && job->key == key)
		{
			saving = true;
		}
	}
	unlock(jobs);
	return saving;
}

void fda_jobs_busy(fda_jobs* jobs, ui_agent_list* out)
{
	char line[32 + FD_PATH_TEXT];
	lock(jobs);
	for (uint32_t i = 0; i < jobs->count; ++i)
	{
		const fda_job* job = record_at(jobs, i);
		const char* doing = job->kind == FDA_JOB_OPEN ? "opening" : job->kind == FDA_JOB_SAVE ? "saving" : "exporting";
		const int n = snprintf(line, sizeof line, "%s %.*s", doing, (int)job->path_len, (const char*)job->path);
		if (n > 0)
		{
			const size_t len = (size_t)n < sizeof line ? (size_t)n : sizeof line - 1;
			ui_agent_list_add(out, dd_string_make((const uint8_t*)line, len));
		}
	}
	unlock(jobs);
}
