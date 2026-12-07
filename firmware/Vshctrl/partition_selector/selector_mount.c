/* GPL-3.0-or-later */
#ifdef SELECTOR_MOUNT_TEST
#include "test_mount_platform.h"
#else
#include <pspiofilemgr_kernel.h>
#include <pspkernel.h>
#include <pspusb.h>
#include "systemctrl.h"
#include "selector_io.h"
#endif

#include "partition_route.h"
#include "memory_stick_partition_catalog.h"
#include "selector_mount.h"
#include "sony_mkdir_ram.h"

enum { FAT_INSERT = 1, FAT_REMOVE = 2, FAT_READ_ONLY = 0x20, FAT_READY = 0x0f,
       POLL_US = 10000, READY_POLLS = 500, PREFLIGHT_POLLS = 25 };
static volatile int registered;
static int backing_used;
static SceUID raw_media = -1;

enum AttachStage {
    ATTACH_USB = 40, ATTACH_DETACHED, ATTACH_WRITABLE_RESET, ATTACH_BACKING,
    ATTACH_SIGNAL, ATTACH_WAIT, ATTACH_IDENTITY, ATTACH_PREPARE, ATTACH_RAW_MEDIA, ATTACH_LAYOUT,
};

struct AttachAttempt {
    struct SonyFatDetection state;
    unsigned detail;
    int io_result;
};

static int probe(struct SonyFatDetection *state, uint32_t event)
{
    return partition_slot_current() && sony_fat_stock_detection(state) &&
           (!event || state->event == event) && !state->event_result && state->event_name_matches &&
           state->waiters == 1 && !state->activity && !(state->pending & (FAT_INSERT | FAT_REMOVE)) &&
           !state->media_result && state->present == 1 && partition_slot_current();
}

static int detached(const struct SonyFatDetection *state)
{
    return !state->handle && !state->mounts && !(state->state & ~FAT_READ_ONLY) && !partition_backing_is_open();
}

static int mounted(const struct SonyFatDetection *state, int alternate)
{
    /* A physical reinsertion can leave Sony's read-only flag on the stock
       mount. The backing handle and verified identity determine its route. */
    return state->handle && state->mounts == 1 &&
           (state->state & ~FAT_READ_ONLY) == FAT_READY &&
           (!alternate || (state->state & FAT_READ_ONLY)) &&
           partition_backing_is_open() == alternate;
}

static int wait_detector(struct SonyFatDetection *state, uint32_t event)
{
    for (unsigned attempt = 0; attempt < PREFLIGHT_POLLS && partition_slot_current(); ++attempt) {
        if (probe(state, event))
            return 1;
        sceKernelDelayThread(POLL_US);
    }
    return 0;
}

static int wait_state(uint32_t event, int inserting, int alternate, struct SonyFatDetection *state)
{
    for (unsigned attempt = 0; attempt < READY_POLLS && partition_slot_current(); ++attempt) {
        if (probe(state, event) && (inserting ? mounted(state, alternate) : detached(state)))
            return 1;
        sceKernelDelayThread(POLL_US);
    }
    return 0;
}

static int signal(uint32_t event, unsigned change)
{
    struct SonyFatDetection state;
    return probe(&state, event) && sceKernelSetEventFlag((SceUID)event, change) == 0;
}

static int usb_idle(void)
{
    if (!sceKernelFindModuleByName("sceUSB_Stor_Driver"))
        return 1;
    int (*state)(void) = (void *)sctrlHENFindFunction("sceUSB_Driver", "sceUsb_driver", 0xc21645a4);
    int status = state ? state() : -1;
    return status >= 0 && !(status & PSP_USB_ACTIVATED);
}

static int matches_mount(const struct Fat32VolumeIdentity *volume)
{
    struct Fat32VolumeIdentity mounted_volume;
    return sony_fat_stock_boot_identity(&mounted_volume) &&
           prox_ms_same_volume(&mounted_volume, volume) && partition_slot_current();
}

static int remove_backing_driver(void)
{
    if (registered && !partition_backing_remove())
        return 0;
    registered = 0;
    backing_used = 0;
    return 1;
}

static int release_backing(void)
{
    if (!remove_backing_driver())
        return 0;
    if (raw_media >= 0) {
        int result = sceIoClose(raw_media);
        raw_media = -1;
        if (result < 0) {
            return 0;
        }
    }
    return 1;
}

static int detach(uint32_t event)
{
    struct SonyFatDetection state;
    int interrupt = partition_backing_is_open();
    if (interrupt)
        partition_backing_interrupt_reads(1);
    int removed = probe(&state, event) &&
                  (detached(&state) || (signal(event, FAT_REMOVE) && wait_state(event, 0, 0, &state)));
    if (interrupt)
        partition_backing_interrupt_reads(0);
    return removed;
}

static int prepare_backing(const struct Fat32VolumeIdentity *volume, struct AttachAttempt *attempt)
{
    struct PartitionView extent = {volume->start, volume->sectors};
    if (registered)
        return partition_backing_retarget(&extent);
    attempt->io_result = partition_backing_install(&extent);
    if (attempt->io_result < 0)
        return 0;
    registered = 1;
    return 1;
}

static int attach(uint32_t event, const struct Fat32VolumeIdentity *volume, int alternate,
                  struct AttachAttempt *attempt)
{
    partition_route_select(0);
    attempt->detail = ATTACH_USB;
    if (!usb_idle())
        return 0;
    attempt->detail = ATTACH_DETACHED;
    if (!wait_detector(&attempt->state, event) || !detached(&attempt->state))
        return 0;
    /* A previous alternate open can leave Sony's read-only flag set. */
    attempt->detail = ATTACH_WRITABLE_RESET;
    if (!partition_route_clear_read_only())
        return 0;
    if (alternate) {
        attempt->detail = ATTACH_BACKING;
        /* Sony has closed the old handle. Replace its driver registration
           before attaching another volume. */
        if (backing_used && !remove_backing_driver())
            return 0;
        if (!prepare_backing(volume, attempt))
            return 0;
        backing_used = 1;
        partition_route_select(1);
    }
    attempt->detail = ATTACH_USB;
    if (!usb_idle())
        return 0;
    attempt->detail = ATTACH_SIGNAL;
    if (!signal(event, FAT_INSERT))
        return 0;
    attempt->detail = ATTACH_WAIT;
    if (!wait_state(event, 1, alternate, &attempt->state))
        return 0;
    attempt->detail = ATTACH_IDENTITY;
    for (unsigned poll = 0; poll < PREFLIGHT_POLLS && partition_slot_current(); ++poll) {
        if (probe(&attempt->state, event) && mounted(&attempt->state, alternate) && matches_mount(volume))
            return 1;
        sceKernelDelayThread(POLL_US);
    }
    return 0;
}

static int restore(uint32_t event, const struct Fat32VolumeIdentity *previous, int alternate)
{
    for (unsigned attempt = 0; attempt < READY_POLLS && partition_slot_current(); ++attempt) {
        struct SonyFatDetection state;
        if (probe(&state, event)) {
            if (mounted(&state, alternate) && matches_mount(previous))
                return 1;
            struct AttachAttempt attempt = {0};
            return detach(event) && attach(event, previous, alternate, &attempt);
        }
        sceKernelDelayThread(POLL_US);
    }
    return 0;
}

enum SelectorMountResult selector_mount_change(const struct Fat32VolumeIdentity *previous,
                                                const struct Fat32VolumeIdentity *target,
                                                const struct Fat32VolumeIdentity *stock,
                                                SelectorVerifyDetached verify_detached,
                                                unsigned *detail)
{
    int was_alternate = !prox_ms_same_volume(previous, stock);
    int alternate = !prox_ms_same_volume(target, stock);
    struct SonyFatDetection state;
    *detail = 21;
    if (!usb_idle())
        return SELECTOR_MOUNT_BUSY;
    *detail = 22;
    if (!wait_detector(&state, 0))
        return SELECTOR_MOUNT_WAIT;
    *detail = 23;
    if (!mounted(&state, was_alternate)) {
        return SELECTOR_MOUNT_WAIT;
    }
    *detail = 24;
    struct PartitionView previous_extent = {previous->start, previous->sectors};
    if (was_alternate ? !partition_backing_matches(&previous_extent) : !matches_mount(previous))
        return SELECTOR_MOUNT_WAIT;
    *detail = 25;
    if (!(state.state & FAT_READ_ONLY) && sceIoSync("ms0:", 0) < 0)
        return SELECTOR_MOUNT_WAIT;
    *detail = 26;
    if (!wait_detector(&state, state.event) || !mounted(&state, was_alternate))
        return SELECTOR_MOUNT_WAIT;
    if (!usb_idle())
        return SELECTOR_MOUNT_BUSY;
    uint32_t event = state.event;
    struct AttachAttempt attempt = {0};
    /* Register the replacement backing before detaching the current volume. */
    *detail = ATTACH_PREPARE;
    if (alternate && !registered && !prepare_backing(target, &attempt)) {
        return SELECTOR_MOUNT_BUSY;
    }
    /* The alternate driver borrows Sony's raw read context. Keep the read-only
       whole-device handle open even after the original FAT handle closes. */
    if (alternate && raw_media < 0) {
        *detail = ATTACH_RAW_MEDIA;
        raw_media = sceIoOpen("msstor:", PSP_O_RDONLY, 0);
        if (raw_media < 0 || !partition_slot_current()) {
            release_backing();
            return SELECTOR_MOUNT_BUSY;
        }
    }
    *detail = 27;
    if (!partition_route_install()) {
        if (!partition_backing_is_open())
            release_backing();
        return SELECTOR_MOUNT_BUSY;
    }

    *detail = 31;
    int switched = detach(event);
    unsigned verified = SELECTOR_VERIFIED_PREVIOUS;
    if (switched) {
        *detail = ATTACH_LAYOUT;
        verified = verify_detached(previous, target);
        if (verified == (SELECTOR_VERIFIED_PREVIOUS | SELECTOR_VERIFIED_TARGET)) {
            switched = attach(event, target, alternate, &attempt);
            *detail = attempt.detail;
        } else {
            switched = 0;
        }
    }
    int recovered = !switched && (verified & SELECTOR_VERIFIED_PREVIOUS) &&
                    partition_slot_current() && restore(event, previous, was_alternate);
    if (!switched && !recovered && partition_slot_current())
        detach(event);
    partition_route_select(0);
    int removed = partition_route_remove();
    if (!partition_backing_is_open())
        release_backing();

    if (!removed || !partition_slot_current()) {
        *detail = !removed ? 33 : 34;
        return SELECTOR_MOUNT_UNAVAILABLE;
    }
    if (switched) {
        *detail = 0;
        return SELECTOR_MOUNT_OK;
    }
    return recovered ? SELECTOR_MOUNT_RECOVERED : SELECTOR_MOUNT_UNAVAILABLE;
}

int selector_mount_backing_active(void)
{
    return registered;
}

int selector_mount_raw_media(void)
{
    return raw_media;
}

int selector_mount_release_removed_card(void)
{
    return release_backing() && partition_route_remove();
}
