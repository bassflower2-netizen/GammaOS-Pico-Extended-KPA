/* SPDX-License-Identifier: GPL-2.0-or-later; private bounded newlib boundary. */
#include "blob_runtime.h"
#include <stdint.h>
#include <errno.h>
#include <string.h>
static uint8_t *heap;
static size_t capacity;
#ifdef PCSX_BLOB_NEWLIB
static size_t used;
static struct ps1_blob_host host;
#endif
int ps1_blob_heap_overlaps(const void *p, size_t n)
{
    uintptr_t x = (uintptr_t)p, y = (uintptr_t)heap;
    return heap && n && (x <= y ? y - x < n : x - y < capacity);
}
int ps1_blob_heap_bind(void *p, size_t n, const struct ps1_blob_host *h)
{
    if (heap || !p || ((uintptr_t)p & 15u) || n < 65536 || n > PTRDIFF_MAX ||
        n > UINTPTR_MAX - (uintptr_t)p || !h || !h->fatal) return -1;
    heap = p; capacity = n;
#ifdef PCSX_BLOB_NEWLIB
    host = *h;
#endif
    return 0;
}
#ifdef PCSX_BLOB_NEWLIB
#include <sys/types.h>
#include <sys/stat.h>
void *_sbrk(ptrdiff_t delta)
{
    size_t n = delta < 0 ? (size_t)(-(delta + 1)) + 1u : (size_t)delta;
    if (!heap || (delta < 0 ? n > used : n > capacity - used)) { errno = ENOMEM; return (void *)-1; }
    void *old = heap + used;
    if (delta < 0) used -= n; else used += n;
    return old;
}
__attribute__((noreturn)) static void die(int status)
{ if (host.fatal) host.fatal(host.context, status); __builtin_trap(); }
__attribute__((noreturn)) void __assert_func(const char *file, int line, const char *fn, const char *expr)
{ (void)file; (void)line; (void)fn; (void)expr; die(-99); }
__attribute__((noreturn)) void __assert_fail(const char *expr, const char *file, unsigned line, const char *fn)
{ (void)file; (void)line; (void)fn; (void)expr; die(-99); }
__attribute__((noreturn)) void _exit(int status) { die(status); }
int _getpid(void) { return 1; }
int _kill(int pid, int sig) { (void)pid; (void)sig; errno = ENOSYS; return -1; }
int _open(const char *p, int flags, int mode) { (void)p; (void)flags; (void)mode; errno = ENOSYS; return -1; }
int _close(int fd) { (void)fd; errno = EBADF; return -1; }
ssize_t _read(int fd, void *p, size_t n) { (void)fd; (void)p; (void)n; errno = EBADF; return -1; }
off_t _lseek(int fd, off_t n, int whence) { (void)fd; (void)n; (void)whence; errno = EBADF; return -1; }
int _fstat(int fd, struct stat *s) { (void)fd; (void)s; errno = EBADF; return -1; }
int _isatty(int fd) { (void)fd; errno = ENOTTY; return 0; }
ssize_t _write(int fd, const void *p, size_t n)
{
    if ((fd != 1 && fd != 2) || !host.log || n > INT32_MAX || (n && !p)) { errno = EBADF; return -1; }
    int32_t done = host.log(host.context, fd, p, (uint32_t)n);
    if (done < 0 || (size_t)done > n) { errno = EIO; return -1; }
    return done;
}
void _init(void) {}
void _fini(void) {}
#endif
