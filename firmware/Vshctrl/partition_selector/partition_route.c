/* GPL-3.0-or-later */
#include <pspiofilemgr_kernel.h>
#include <pspkernel.h>
#include <psploadcore.h>
#include <psputils.h>
#include <string.h>

#include "partition_route.h"
#include "systemctrl.h"
#include "selector_io.h"

enum {
    PARTITION_OPENS = 4, OPEN_IMPORT = 0xc8ec, JAL = 0x0c000000,
    SUSPEND_INTR_IMPORT = 0xc8dc, RESUME_INTR_IMPORT = 0xc8e4,
    FAT_CONTEXT = 0x88, FAT_STATE = 0x12c, FAT_MOUNTS = 0x130, FAT_FD = 0x1d0,
    FAT_ACTIVITY = 0x1e0, UPDATE_STATE = 0x5bb4, READ_ONLY = 0x20,
};
static const unsigned sites[PARTITION_OPENS] = {0xc0e4, 0xc158, 0xc184, 0xc1a0};
static const uint32_t delays[PARTITION_OPENS] = {0x00a09021, 0x00a09021, 0x00003021, 0x00a09021};
static const int denied = (int)0x8001000d;
static volatile uint32_t *active_text;
static volatile uint32_t *fat_context;
static uint32_t original, replacement;
static volatile int use_alternate;

static int suspend_interrupts(volatile uint32_t *text)
{
    int (*suspend)(void) = (void *)((uintptr_t)text + SUSPEND_INTR_IMPORT);
    return suspend();
}

static void resume_interrupts(volatile uint32_t *text, int mask)
{
    void (*resume)(int) = (void *)((uintptr_t)text + RESUME_INTR_IMPORT);
    resume(mask);
}

static void update_read_only(int enabled)
{
    typedef void (*UpdateState)(volatile uint32_t *, unsigned, int);
    UpdateState update = (UpdateState)((uintptr_t)active_text + UPDATE_STATE);
    update(fat_context, READ_ONLY, enabled);
}

static int route_open(const char *name, int flags, SceMode mode)
{
    if (!use_alternate)
        return sceIoOpen(name, flags, mode);
    /* Sony retries with read-only access after the read/write open fails. */
    if (!partition_slot_current() || strcmp(name, "msstor0p1:") || flags != (0x04000000 | PSP_O_RDONLY) ||
        !fat_context || fat_context[FAT_FD / 4] || fat_context[FAT_MOUNTS / 4] ||
        (fat_context[FAT_STATE / 4] & ~1u)) {
        return denied;
    }
    int fd = partition_backing_open();
    if (fd < 0)
        return fd;
    if (!partition_slot_current()) {
        sceIoClose(fd);
        return denied;
    }
    /* The stock retry keeps the high flag bit, so Sony does not mark its
       context read-only automatically. Mark it before publishing this fd. */
    update_read_only(1);
    return fd;
}

static uint32_t encode_jal(uintptr_t target)
{
    return JAL | ((target >> 2) & 0x03ffffff);
}

static int linked_stub(const volatile uint32_t *text, unsigned offset)
{
    uint32_t first = text[offset / 4], second = text[offset / 4 + 1];
    return ((first >> 26) == 2 && !second) ||
           (first == 0x03e00008 && (second & 0xfc00003f) == 0x0000000c);
}

static int replace_calls(volatile uint32_t *text, uint32_t from, uint32_t to)
{
    int mask = suspend_interrupts(text);
    for (unsigned index = 0; index < PARTITION_OPENS; ++index) {
        if (text[sites[index] / 4] != from || text[sites[index] / 4 + 1] != delays[index]) {
            resume_interrupts(text, mask);
            return 0;
        }
    }
    for (unsigned index = 0; index < PARTITION_OPENS; ++index)
        text[sites[index] / 4] = to;
    sceKernelDcacheWritebackInvalidateAll();
    sceKernelIcacheInvalidateAll();
    resume_interrupts(text, mask);
    return 1;
}

int partition_route_install(void)
{
    /* The caller first verifies the full Sony FAT instruction profile. */
    uintptr_t address = (uintptr_t)sceKernelFindModuleByName("sceMSFAT_Driver");
    if ((address & 3) || address < 0x88000000u || address > 0x8c000000u - sizeof(SceModule2))
        return 0;
    const SceModule2 *module = (const void *)address;
    if (active_text || module->nsegment != 2 || module->segmentsize[0] < OPEN_IMPORT + 8 ||
        module->segmentsize[1] < FAT_CONTEXT + FAT_ACTIVITY + 4)
        return 0;
    uintptr_t text = module->text_addr, target = (uintptr_t)route_open;
    if ((text >> 28) != (target >> 28) || (target & 3))
        return 0;
    original = encode_jal(text + OPEN_IMPORT);
    replacement = encode_jal(target);
    volatile uint32_t *code = (volatile uint32_t *)text;
    if (!linked_stub(code, SUSPEND_INTR_IMPORT) || !linked_stub(code, RESUME_INTR_IMPORT) ||
        !replace_calls(code, original, replacement))
        return 0;
    active_text = code;
    fat_context = (volatile uint32_t *)(module->segmentaddr[1] + FAT_CONTEXT);
    return 1;
}

int partition_route_remove(void)
{
    if (!active_text)
        return 1;
    if (!replace_calls(active_text, replacement, original))
        return 0;
    active_text = NULL;
    fat_context = NULL;
    return 1;
}

int partition_route_clear_read_only(void)
{
    if (!active_text || use_alternate)
        return 0;
    int mask = suspend_interrupts(active_text);
    uint32_t state = fat_context[FAT_STATE / 4];
    int idle = !(state & ~READ_ONLY) && !fat_context[FAT_MOUNTS / 4] &&
               !fat_context[FAT_FD / 4] && !fat_context[FAT_ACTIVITY / 4];
    if (idle && (state & READ_ONLY)) {
        /* Sony leaves the read-only bit set when closing the block descriptor. */
        update_read_only(0);
    }
    resume_interrupts(active_text, mask);
    return idle;
}

void partition_route_select(int alternate)
{
    use_alternate = alternate;
}
