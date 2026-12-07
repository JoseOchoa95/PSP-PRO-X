/* GPL-3.0-or-later */
#include <pspiofilemgr_kernel.h>
#include <pspthreadman.h>

#include "selector_io.h"

enum { CONTROLLER_REGISTER = 0x0203d802, CONTROLLER_UNREGISTER = 0x0201d803, SLOT_CHANGE = 3 };
static SceUID event = -1;
static uint32_t registration;
static int registered;

static int controller_profile(void)
{
    /* These instructions guard the two controller commands and their
       independent event slots in the already identified Sony module. */
    static const struct {
        unsigned offset;
        uint32_t word;
    } signatures[] = {
        {0xd5f0, 0x3442d803}, {0xd6a0, 0x3442d802}, {0xd808, 0xaca40000},
        {0xd81c, 0x2a420020}, {0xd844, 0xae120000}, {0xd8e4, 0xac400000},
    };
    const volatile uint32_t *text = (const void *)selector_reader.text;
    if (!text)
        return 0;
    for (unsigned i = 0; i < sizeof(signatures) / sizeof(signatures[0]); ++i) {
        if (text[signatures[i].offset / 4] != signatures[i].word)
            return 0;
    }
    return 1;
}

int partition_slot_start(void)
{
    if (event >= 0 || !controller_profile())
        return (int)0x80010013;
    event = sceKernelCreateEventFlag("PRO-X partition slot", 0, 0, NULL);
    if (event < 0)
        return event;
    registration = UINT32_MAX;
    int result = sceIoDevctl("mscmhc0:", CONTROLLER_REGISTER, &event, sizeof(event),
                             &registration, sizeof(registration));
    if (result < 0)
        return result;
    registered = 1;
    if (registration >= 32)
        return (int)0x80010016;
    /* Registration signals insertion for an already-present card. Preserve
       any removal bit, and leave later physical changes latched. */
    return sceKernelClearEventFlag(event, ~1u);
}

int partition_slot_current(void)
{
    if (selector_card_changed || !registered || event < 0)
        return 0;
    SceKernelEventFlagInfo info = {.size = sizeof(info)};
    if (sceKernelReferEventFlagStatus(event, &info) < 0 || (info.currentPattern & SLOT_CHANGE))
        selector_card_changed = 1;
    return !selector_card_changed;
}

int partition_slot_stop(void)
{
    if (registered) {
        if (registration >= 32 || sceIoDevctl("mscmhc0:", CONTROLLER_UNREGISTER,
                                               &registration, sizeof(registration), NULL, 0) < 0)
            return 0;
        registered = 0;
    }
    if (event >= 0 && sceKernelDeleteEventFlag(event) < 0)
        return 0;
    event = -1;
    return 1;
}
