/* GPL-3.0-or-later */
#include <pspiofilemgr_kernel.h>
#include <pspthreadman.h>
#include <string.h>

#include "probe.h"
#include "selector_io.h"

#define DEVICE "pxsw0:"
static const int io_error = (int)0x80010005;
static struct PartitionView extent;
static PspIoDrvFileArg *backing;
static SceUID opener = -1;
static SceOff cursor;
static volatile int reads_interrupted;
static unsigned char transfer[SECTOR_BYTES] __attribute__((aligned(64)));

static int lifecycle(PspIoDrvArg *arg)
{
    (void)arg;
    return 0;
}

static int open_view(PspIoDrvFileArg *arg, char *name, int flags, SceMode mode)
{
    (void)mode;
    if (!partition_slot_current() || backing || arg->fs_num || sceKernelGetThreadId() != opener ||
        (flags & ~0x04000000) != PSP_O_RDONLY || (name && *name && strcmp(name, "/")))
        return io_error;
    backing = arg;
    cursor = 0;
    return 0;
}

static int close_view(PspIoDrvFileArg *arg)
{
    if (!backing || backing != arg)
        return io_error;
    backing = NULL;
    cursor = 0;
    return 0;
}

static int read_view(PspIoDrvFileArg *arg, char *out, int bytes)
{
    if (!partition_slot_current() || backing != arg || !backing || bytes < 0 || bytes % SECTOR_BYTES ||
        (SceOff)bytes > (SceOff)extent.sectors * SECTOR_BYTES - cursor)
        return io_error;
    for (int offset = 0; offset < bytes; offset += SECTOR_BYTES) {
        uint32_t lba;
        if (reads_interrupted || !view_sector(&extent, cursor / SECTOR_BYTES, &lba))
            return io_error;
        if (!partition_slot_read(&selector_reader, lba, transfer) || selector_card_changed) {
            return io_error;
        }
        if (reads_interrupted)
            return io_error;
        memcpy(out + offset, transfer, SECTOR_BYTES);
        cursor += SECTOR_BYTES;
    }
    return bytes;
}

static SceOff seek_view(PspIoDrvFileArg *arg, SceOff offset, int whence)
{
    if (!partition_slot_current() || backing != arg || !backing)
        return io_error;
    SceOff next = view_seek(&extent, cursor, offset, whence);
    if (next < 0)
        return io_error;
    cursor = next;
    return cursor;
}

static int ioctl_view(PspIoDrvFileArg *arg, unsigned command, void *in, int in_bytes,
                      void *out, int out_bytes)
{
    if (!partition_slot_current() || backing != arg || !backing || in || in_bytes || !out)
        return io_error;
    if (command == 0x02125803 && out_bytes == 96) {
        memset(out, 0, out_bytes);
        return 0;
    }
    if (out_bytes != 4)
        return io_error;
    uint32_t value;
    switch (command) {
    case 0x02125001: /* Medium present for the verified backing descriptor. */
    case 0x02125008: /* Memory Stick PRO backing device. */
    case 0x02125009: /* Write-protection query. */
        value = 1;
        break;
    case 0x02125006:
        value = extent.sectors;
        break;
    default:
        return io_error;
    }
    memcpy(out, &value, sizeof(value));
    return 0;
}

static PspIoDrvFuncs functions = {
    .IoInit = lifecycle, .IoExit = lifecycle,
    .IoOpen = open_view, .IoClose = close_view,
    .IoRead = read_view, .IoLseek = seek_view, .IoIoctl = ioctl_view,
};

static PspIoDrv driver = {
    .name = "pxsw", .dev_type = 4, .unk2 = SECTOR_BYTES,
    .name2 = "PRO-X read-only partition", .funcs = &functions,
};

int partition_backing_install(const struct PartitionView *partition)
{
    extent = *partition;
    return sceIoAddDrv(&driver);
}

int partition_backing_retarget(const struct PartitionView *partition)
{
    if (backing || !partition_slot_current())
        return 0;
    extent = *partition;
    return 1;
}

int partition_backing_remove(void)
{
    return !backing && sceIoDelDrv("pxsw") == 0;
}

int partition_backing_open(void)
{
    opener = sceKernelGetThreadId();
    int fd = sceIoOpen(DEVICE, 0x04000000 | PSP_O_RDONLY, 0);
    opener = -1;
    return fd;
}

int partition_backing_is_open(void)
{
    return backing != NULL;
}

int partition_backing_matches(const struct PartitionView *partition)
{
    return backing && extent.start == partition->start && extent.sectors == partition->sectors;
}

void partition_backing_interrupt_reads(int interrupt)
{
    reads_interrupted = interrupt;
}
