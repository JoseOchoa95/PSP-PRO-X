/* Identify the resident worker before reclaiming stale flash0 slots. GPL-3.0-or-later */
#ifdef PROX_RESIDENT_PREINSTALL_TEST
#include "resident_loader_shim.h"
#else
#include <pspkernel.h>
#include <pspiofilemgr.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "config.h"
#include "prox_native_install.h"
#include "prox_resident_retirement.h"
#include "prox_resident_slot.h"
#include "resident_preinstall.h"

enum { PSP_HEADER = 0x150, MAX_VSH_BYTES = 512 * 1024 };
static const int missing = (int)0x80010002u;

static uint32_t le32(const unsigned char *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int worker_reference(const unsigned char *elf, unsigned int size, char build[19])
{
    static const char prefix[] = PROX_RESIDENT_SLOT_PREFIX;
    char match[19];
    if (size < 52 || memcmp(elf, "\x7f" "ELF\1\1\1", 7) ||
        elf[16] != 0xa0 || elf[17] != 0xff || elf[18] != 8 || elf[19])
        return -1;
    for (unsigned int i = 0; i + PROX_RESIDENT_SLOT_BYTES <= size; ++i) {
        const unsigned char *name = elf + i + sizeof(prefix) - 1;
        if (memcmp(elf + i, prefix, sizeof(prefix) - 1) || memcmp(name + 12, ".prx", 5))
            continue;
        memcpy(match, "pro-x-", 6);
        memcpy(match + 6, name, 12);
        match[18] = 0;
        if (prox_resident_build_id(match))
            continue;
        if (*build && strcmp(build, match))
            return -1;
        memcpy(build, match, sizeof(match));
    }
    return *build ? 0 : -1;
}

static int installed_worker(char build[19])
{
    SceIoStat stat;
    int present = sceIoGetstat(PATH_VSHCTRL, &stat);
    if (present == missing)
        return 0;
    if (present < 0 || !FIO_S_ISREG(stat.st_mode) ||
        stat.st_size <= PSP_HEADER || stat.st_size > MAX_VSH_BYTES)
        return -1;
    unsigned int size = (unsigned int)stat.st_size;
    unsigned char *packed = malloc(size);
    if (!packed)
        return -1;
    SceUID fd = sceIoOpen(PATH_VSHCTRL, PSP_O_RDONLY, 0);
    int size_read = fd < 0 ? -1 : sceIoRead(fd, packed, size);
    unsigned char extra;
    int eof = size_read == (int)size ? sceIoRead(fd, &extra, 1) : -1;
    int closed = fd < 0 ? -1 : sceIoClose(fd);
    unsigned int unpacked_size = size_read == (int)size ? le32(packed + 0x28) : 0;
    int result = -1;
    if (!eof && !closed && !memcmp(packed, "~PSP", 4) && !memcmp(packed + 0x0a, "VshCtrl", 8) &&
        le32(packed + 0x2c) == size && le32(packed + 0xb0) == size - PSP_HEADER &&
        unpacked_size >= 52 && unpacked_size <= MAX_VSH_BYTES) {
        unsigned char *elf = malloc(unpacked_size + 1u);
        if (elf) {
            z_stream stream = {0};
            stream.next_in = packed + PSP_HEADER;
            stream.avail_in = size - PSP_HEADER;
            stream.next_out = elf;
            stream.avail_out = unpacked_size + 1u;
            if (inflateInit2(&stream, 31) == Z_OK) {
                if (inflate(&stream, Z_FINISH) == Z_STREAM_END &&
                    !stream.avail_in && stream.total_out == unpacked_size)
                    result = worker_reference(elf, unpacked_size, build);
                inflateEnd(&stream);
            }
            free(elf);
        }
    }
    free(packed);
    return result;
}

int prox_resident_restore_flash0(void)
{
    int synced = sceIoSync("flash0:", 0);
    int unassigned = sceIoUnassign("flash0:");
    int assigned = unassigned < 0 ? unassigned :
        sceIoAssign("flash0:", "lflash0:0,0", "flashfat0:", IOASSIGN_RDONLY, NULL, 0);
    return synced < 0 || assigned < 0 ? -1 : 0;
}

int prox_resident_cleanup_before_install(const char *target_build)
{
    SceIoStat stat;
    if (sceIoGetstat("ms0:/PROXDIAG/" PROX_DEDICATED_COMMITTED_NAME, &stat) != missing)
        return -1;

    char installed[19] = {0};
    if (installed_worker(installed) < 0)
        return -2;
    if (sceIoUnassign("flash0:") < 0)
        return -1;
    if (sceIoAssign("flash0:", "lflash0:0,0", "flashfat0:", IOASSIGN_RDWR, NULL, 0) < 0) {
        sceIoAssign("flash0:", "lflash0:0,0", "flashfat0:", IOASSIGN_RDONLY, NULL, 0);
        return -1;
    }
    int result = prox_resident_retire_before_install(installed, target_build);
    return prox_resident_restore_flash0() < 0 ? -1 : result;
}
