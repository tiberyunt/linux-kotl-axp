/* SPDX-License-Identifier: MIT
 * Keep Darwin's uuid_t from colliding with Linux modpost's own typedef. */
#ifndef ALPHA_KERNEL_HOST_H
#define ALPHA_KERNEL_HOST_H
#define uuid_t darwin_system_uuid_t
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <stdlib.h>
#include <unistd.h>
#undef uuid_t
#ifdef __APPLE__
#include <errno.h>
#ifndef O_LARGEFILE
#define O_LARGEFILE 0
#endif
/* Linux 7.3's initramfs generator falls back to read/write on this error. */
static inline ssize_t copy_file_range(int in, off_t *in_offset, int out,
                                      off_t *out_offset, size_t bytes, unsigned flags)
{
    (void)in; (void)in_offset; (void)out; (void)out_offset;
    (void)bytes; (void)flags;
    errno = ENOSYS;
    return -1;
}
#endif
#endif
