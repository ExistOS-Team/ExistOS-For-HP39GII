#ifndef HP39_MPY_H
#define HP39_MPY_H

#include <stddef.h>

#define HP39_MPY_SOURCE_MAX 8192u
#define HP39_MPY_INPUT_MAX 64u
#define HP39_MPY_ROWS 24u
#define HP39_MPY_COLUMN_ROWS 256u

#ifdef __cplusplus
extern "C" {
#endif

/* Single interpreter; invoke only on the dedicated >=28 KiB worker stack.
 * src is an explicit byte span (no terminator required), at most HP39_MPY_SOURCE_MAX bytes;
 * heap must be 8-byte aligned and between 16 and 24 KiB inclusive.
 * Callbacks run synchronously; out's byte span is valid until it returns.
 * poll: 0 continue, 1 raise catchable KeyboardInterrupt, >=2 stop outright.
 * read_line: write 0..capacity ASCII bytes and return their count, -1 for
 * EOF, -2 for forced stop. NULL is EOF. The worker may wait for its UI;
 * the callback must not retain the destination pointer or invoke the VM.
 * show_data: copy the supplied 1..HP39_MPY_ROWS doubles per column before
 * returning nonzero; y is NULL for one column. No interpreter references.
 * Zero means allocation failed; NULL callback disables publication.
 * error_line, if provided, receives the innermost uncaught physical input
 * line (1-based), or 0 if unavailable. No interpreter pointer survives.
 * Return: 0 success, 1 uncaught Python exception, 2 forced stop, -1 invalid
 * arguments or already active. A fresh interpreter is created for each run.
 */
int hp39_mpy_run(const char *src, size_t len, void *heap, size_t bytes, void *ctx,
                 void (*out)(void *, const char *, size_t), int (*poll)(void *),
                 int (*read_line)(void *, char *, size_t),
                 int (*show_data)(void *, const double *, const double *, size_t),
                 unsigned *error_line);
/* Extended entry point for the local worksheet bridge. Read(NULL) returns
 * the immutable parked column length or -1; read(value) returns 1 or 0.
 * stage() copies finite/NAN values into a transient native review record.
 * No callback may persist records, overwrite a cell or invoke a VM.
 */
int hp39_mpy_run_columns(const char *src, size_t len, void *heap, size_t bytes, void *ctx,
                 void (*out)(void *, const char *, size_t), int (*poll)(void *),
                 int (*read_line)(void *, char *, size_t),
                 int (*show_data)(void *, const double *, const double *, size_t),
                 unsigned *error_line,
                 int (*read_column)(void *,unsigned,unsigned,double *),
                 int (*stage_column)(void *,unsigned,const double *,size_t));

int hp39_mpy_run_transfer(const char *src, size_t len, void *heap, size_t bytes, void *ctx,
                 void (*out)(void *, const char *, size_t), int (*poll)(void *),
                 int (*read_line)(void *, char *, size_t),
                 int (*show_data)(void *, const double *, const double *, size_t),
                 unsigned *error_line,
                 int (*read_column)(void *,unsigned,unsigned,double *),
                 int (*stage_column)(void *,unsigned,const double *,size_t),
                 int (*read_matrix)(void *,unsigned,double *,unsigned *,unsigned *),
                 int (*stage_matrix)(void *,unsigned,const double *,unsigned,unsigned));

#ifdef __cplusplus
}
#endif

#endif
