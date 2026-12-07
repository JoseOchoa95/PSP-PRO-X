/* GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "partition_route.h"
#include "selector_mount.h"
#include "sony_mkdir_ram.h"
#include "test_mount_platform.h"

static const struct Fat32VolumeIdentity volumes[] = {
    {2048, 230686720, 1, "PART 1"},
    {230688768, 230686720, 2, "PART 2"},
    {461375488, 39319552, 3, "PART 3"},
};
static const struct Fat32VolumeIdentity *mounted = &volumes[0], *backend;
static unsigned removes, inserts, reads, detector_busy, syncs;
static int route, select_alternate, present = 1, read_only, usb_active, storage_loaded, remove_on_insert;
static unsigned installs, retargets, alternate_identity_busy;
static int install_error;
static int raw_open, raw_error;
static int sync_result;
static int reads_interrupted;
static unsigned interrupted_mounts;
static unsigned verified_layout = SELECTOR_VERIFIED_PREVIOUS | SELECTOR_VERIFIED_TARGET;
static const struct Fat32VolumeIdentity *fail_target;

int sony_fat_stock_detection(struct SonyFatDetection *state)
{
    *state = (struct SonyFatDetection){
        .present = present, .event = 7, .event_name_matches = 1, .waiters = 1,
        .activity = detector_busy != 0,
        .state = (mounted ? 0x0f : 0) | (read_only ? 0x20 : 0),
        .handle = mounted ? 23 : 0, .mounts = mounted ? 1 : 0,
    };
    return 1;
}

int sony_fat_stock_boot_identity(struct Fat32VolumeIdentity *result)
{
    if (!mounted)
        return 0;
    if (mounted != &volumes[0] && alternate_identity_busy) {
        --alternate_identity_busy;
        return 0;
    }
    *result = *mounted;
    ++reads;
    return 1;
}

int sceIoSync(const char *path, unsigned flags)
{
    assert(!strcmp(path, "ms0:") && !flags && mounted);
    ++syncs;
    return sync_result;
}

SceUID sceIoOpen(const char *path, int flags, unsigned mode)
{
    assert(!strcmp(path, "msstor:") && flags == PSP_O_RDONLY && !mode && !raw_open);
    if (raw_error)
        return raw_error;
    raw_open = 1;
    return 42;
}

int sceIoClose(SceUID fd)
{
    assert(fd == 42 && raw_open && !partition_backing_is_open());
    raw_open = 0;
    return 0;
}

int sceKernelSetEventFlag(SceUID event, unsigned bits)
{
    assert(event == 7 && route);
    if (bits == 2) {
        if (partition_backing_is_open())
            assert(reads_interrupted);
        mounted = NULL;
        ++removes;
    } else {
        assert(bits == 1 && !mounted && !reads_interrupted);
        ++inserts;
        if (remove_on_insert) {
            present = 0;
            return 0;
        }
        const struct Fat32VolumeIdentity *candidate = select_alternate ? backend : &volumes[0];
        assert(candidate);
        assert(!select_alternate || raw_open);
        if (candidate != fail_target) {
            mounted = candidate;
            read_only = select_alternate;
        }
    }
    return 0;
}

int sceKernelDelayThread(unsigned delay)
{
    assert(delay == 10000);
    if (detector_busy)
        --detector_busy;
    return 0;
}

static int usb_state(void)
{
    return usb_active ? PSP_USB_ACTIVATED : 0;
}

void *sceKernelFindModuleByName(const char *name)
{
    assert(!strcmp(name, "sceUSB_Stor_Driver"));
    return storage_loaded ? &usb_active : NULL;
}

void *sctrlHENFindFunction(const char *module, const char *library, unsigned nid)
{
    assert(!strcmp(module, "sceUSB_Driver") && !strcmp(library, "sceUsb_driver") && nid == 0xc21645a4u);
    return (void *)usb_state;
}

int partition_slot_current(void)
{
    return present;
}

static int set_backing(const struct PartitionView *extent)
{
    for (unsigned i = 1; i < sizeof(volumes) / sizeof(volumes[0]); ++i) {
        if (extent->start == volumes[i].start && extent->sectors == volumes[i].sectors) {
            backend = &volumes[i];
            return 1;
        }
    }
    return 0;
}

int partition_backing_install(const struct PartitionView *extent)
{
    assert(!backend && (!mounted || mounted == &volumes[0]));
    ++installs;
    if (install_error)
        return install_error;
    return set_backing(extent) ? 0 : -1;
}

int partition_backing_retarget(const struct PartitionView *extent)
{
    assert(backend && !mounted);
    ++retargets;
    return set_backing(extent);
}

int partition_backing_remove(void)
{
    if (!backend || (mounted && mounted == backend))
        return 0;
    backend = NULL;
    return 1;
}

int partition_backing_is_open(void)
{
    return backend && mounted == backend;
}

int partition_backing_matches(const struct PartitionView *extent)
{
    return partition_backing_is_open() && backend->start == extent->start && backend->sectors == extent->sectors;
}

void partition_backing_interrupt_reads(int interrupt)
{
    if (interrupt) {
        assert(partition_backing_is_open() && !reads_interrupted);
        ++interrupted_mounts;
    }
    reads_interrupted = interrupt;
}

int partition_route_install(void)
{
    assert(!route && !select_alternate);
    route = 1;
    return 1;
}

int partition_route_remove(void)
{
    assert(!select_alternate);
    route = 0;
    return 1;
}

int partition_route_clear_read_only(void)
{
    assert(route && !mounted && !select_alternate);
    read_only = 0;
    return 1;
}

void partition_route_select(int alternate)
{
    select_alternate = alternate;
}

static unsigned verify_detached(const struct Fat32VolumeIdentity *previous, const struct Fat32VolumeIdentity *target)
{
    assert(previous && target && previous != target);
    assert(!mounted && raw_open && route && !reads_interrupted);
    return verified_layout;
}

static enum SelectorMountResult switch_volume(unsigned from, unsigned to, unsigned *detail)
{
    return selector_mount_change(&volumes[from], &volumes[to], &volumes[0], verify_detached, detail);
}

int main(void)
{
    unsigned detail = 0;
    usb_active = storage_loaded = 1;
    assert(switch_volume(0, 2, &detail) == SELECTOR_MOUNT_BUSY);
    assert(!inserts && !removes && !route && detail == 21);
    storage_loaded = 0;
    detector_busy = 50;
    assert(switch_volume(0, 2, &detail) == SELECTOR_MOUNT_WAIT);
    assert(!inserts && !removes && !route && detail == 22);
    detector_busy = 0;
    sync_result = -1;
    assert(switch_volume(0, 2, &detail) == SELECTOR_MOUNT_WAIT);
    assert(!inserts && !removes && !route && detail == 25);
    sync_result = 0;
    install_error = -1;
    assert(switch_volume(0, 2, &detail) == SELECTOR_MOUNT_BUSY);
    assert(mounted == &volumes[0] && !inserts && !removes && !route && detail == 47);
    install_error = 0;
    raw_error = -1;
    assert(switch_volume(0, 2, &detail) == SELECTOR_MOUNT_BUSY);
    assert(mounted == &volumes[0] && !inserts && !removes && !route && !backend && !raw_open && detail == 48);
    raw_error = 0;
    detector_busy = 2;
    alternate_identity_busy = 2;
    assert(switch_volume(0, 2, &detail) == SELECTOR_MOUNT_OK);
    assert(read_only && mounted == &volumes[2] && backend == &volumes[2] && !route && !detail && !detector_busy);
    assert(!alternate_identity_busy && installs == 3 && raw_open && selector_mount_raw_media() == 42);
    fail_target = &volumes[1];
    assert(switch_volume(2, 1, &detail) == SELECTOR_MOUNT_RECOVERED);
    assert(read_only && mounted == &volumes[2] && backend == &volumes[2] && !route);
    assert(detail == 45 && installs == 5 && raw_open);
    fail_target = NULL;
    assert(switch_volume(2, 1, &detail) == SELECTOR_MOUNT_OK);
    assert(read_only && mounted == &volumes[1] && !route && installs == 6 && retargets == 1);
    alternate_identity_busy = 100;
    assert(switch_volume(1, 0, &detail) == SELECTOR_MOUNT_OK);
    assert(alternate_identity_busy == 100 && interrupted_mounts == 3 && !reads_interrupted);
    alternate_identity_busy = 0;
    assert(!read_only && mounted == &volumes[0] && !backend && !route && !raw_open && selector_mount_raw_media() < 0);
    remove_on_insert = 1;
    assert(switch_volume(0, 2, &detail) == SELECTOR_MOUNT_UNAVAILABLE);
    assert(!mounted && !backend && !route && !present && !raw_open);
    assert(inserts == 6 && removes == 5 && reads > 5);
    assert(installs == 7 && retargets == 2);
    assert(selector_mount_release_removed_card());
    /* Sony can reinsert its own stock backing with the previous FAT mode bit. */
    remove_on_insert = 0;
    present = 1;
    mounted = &volumes[0];
    read_only = 1;
    unsigned before = syncs;
    assert(switch_volume(0, 1, &detail) == SELECTOR_MOUNT_OK);
    assert(read_only && mounted == &volumes[1] && syncs == before);
    assert(switch_volume(1, 0, &detail) == SELECTOR_MOUNT_OK);
    assert(!read_only && mounted == &volumes[0] && syncs == before && selector_mount_raw_media() < 0);
    verified_layout = SELECTOR_VERIFIED_PREVIOUS;
    before = inserts;
    assert(switch_volume(0, 1, &detail) == SELECTOR_MOUNT_RECOVERED && detail == 49);
    assert(mounted == &volumes[0] && inserts == before + 1);
    verified_layout = SELECTOR_VERIFIED_TARGET;
    before = inserts;
    assert(switch_volume(0, 1, &detail) == SELECTOR_MOUNT_UNAVAILABLE && detail == 49);
    assert(!mounted && inserts == before);
    puts("PASS switch transaction: prepared backing, identity retry, alternate-to-alternate, rollback, USB busy and removal");
}
