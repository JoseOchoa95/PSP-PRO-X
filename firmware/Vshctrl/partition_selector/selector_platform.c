/* GPL-3.0-or-later */
#include <pspiofilemgr_kernel.h>
#include <pspkernel.h>
#include <pspsdk.h>
#include <pspsysmem_kernel.h>
#include <pspthreadman_kernel.h>
#include <psputility_sysparam.h>
#include <psputils.h>
#include <psputilsforkernel.h>
#include <string.h>

#include "memory_stick_partition_catalog.h"
#include "selector_mount.h"
#include "selector_platform.h"
#include "selector_ui.h"
#include "selector_window.h"
#include "selector_ui_image.h"
#include "sony_mkdir_ram.h"
#include "systemctrl.h"
#include "selector_io.h"

enum { XMB_USER_LEVEL = 4, MAX_CARD_SECTORS = 1953125000u, RAW_CAPACITY = 0x02125006 };
enum {
    XMB_HAS_CONTEXT = 0x210d8, XMB_CURRENT_ITEM = 0x2164c,
    XMB_CONTEXT_COUNT = 0x2196c, XMB_CONTEXT_ROWS = 0x21b80, XMB_CONTEXT_ROW = 0x21a4c,
    XMB_OPTION_TEXT = 0x3f1b0, XMB_ACTION = 0x16a70, XMB_SET_COUNT = 0x3f268,
    XMB_CLOSE_CONTEXT = 0x3004c, XMB_FRAME = 0xc778, XMB_READ_PAD = 0x3faf0, XMB_NOTICE = 0x25958,
    XMB_STATUS = 0x38360, XMB_GENERATION = 0x3836c,
    XMB_STATUS_DATA = 0x7544, XMB_GENERATION_DATA = 0x7548, XMB_LAST_CONTEXT_DATA = 0x7368,
    XMB_FIND_OWNER = 0x3f060, XMB_OWNER_NAME = 0x4411c, XMB_RESOURCE_DATA = 0x6188,
    PAF_SET_BODY = 0xe1dbc, PAF_COPY_WIDE = 0x155744, PAF_SET_TEXT = 0xf43ac,
    PAF_LAYOUT_BODY = 0xdf698, PAF_BODY_TEXT_CALL = 0xdf870,
    PAF_SCROLL_METHODS = 0x103454, PAF_SCROLL_UPDATE = 0xf5be4,
    PAF_SCROLL_TOTAL = 0x103510, PAF_SCROLL_VISIBLE = 0x1035d4, PAF_SCROLL_POSITION = 0x103698,
    PAF_SCROLL_REFRESH = 0xeee00,
    GUI_OPEN = 0x10a8, GUI_CLOSE = 0x16b4, GUI_CONFIRM_GUIDE = 0x220, GUI_BACK_GUIDE = 0x280,
    GUI_ACCEPT_LABEL = 0x6a0, GUI_BACK_LABEL = 0x6c0,
    GUI_REPLACE_CONFIRM_LABEL = 0x3d0, GUI_REPLACE_BACK_LABEL = 0x460, XMB_RELEASE_WIDE = 0x3e064,
    MEDIA_READY = 2, WORKER_POLL_US = 100000, MEDIA_WAIT_US = 5000000,
    CATALOG_ATTEMPTS = 6, MIN_RETRY_POLLS = 10, MAX_RETRY_POLLS = 80,
    PROGRESS_MIN_US = 650000, SWITCH_WAIT_US = 2000000,
};

enum { OPEN, COUNT, ROWS, ROW, TEXT, ACTION, SET_COUNT, FRAME, PAD, NOTICE, HOOK_COUNT };
struct SelectorAllocation {
    struct PartitionSelectorUi ui;
    uint32_t request[2], jumps[HOOK_COUNT][4];
    unsigned char image[sizeof(selector_ui_code)] __attribute__((aligned(4)));
};

struct XmbPatch {
    unsigned call, original, delay, hook;
};

static const struct XmbPatch patches[] = {
    {0x1ca44, XMB_HAS_CONTEXT, 0xafb10004, OPEN},
    {0x30380, XMB_CONTEXT_COUNT, 0x8e24618c, COUNT},
    {0x30410, XMB_CONTEXT_COUNT, 0xaca37368, COUNT},
    {0x30670, XMB_CONTEXT_ROWS, 0x0010bc00, ROWS},
    {0x306dc, XMB_CONTEXT_ROW, 0x02a02821, ROW},
    {0x30878, XMB_CONTEXT_ROW, 0x00402821, ROW},
    {0x30690, XMB_OPTION_TEXT, 0x00402821, TEXT},
    {0x308b4, XMB_ACTION, 0x8e040034, ACTION},
    {0x3038c, XMB_SET_COUNT, 0x02002021, SET_COUNT},
    {0x14e38, XMB_FRAME, 0x00000000, FRAME},
    {0x15018, XMB_READ_PAD, 0x24050001, PAD},
    {0x1a9b8, XMB_NOTICE, 0x00003021, NOTICE},
    {0x1c944, XMB_NOTICE, 0x8e04618c, NOTICE},
};

struct StockReader selector_reader;
volatile int selector_card_changed;
static struct SelectorAllocation *application;
static const volatile uint32_t *media_status, *media_generation;
static unsigned cookie, installed_at;
enum CatalogState { CATALOG_PENDING, CATALOG_READY, CATALOG_FAILED };
static struct {
    struct ProxMemoryStickCatalog catalog;
    unsigned generation, active;
    enum CatalogState state;
    unsigned verified_epoch;
    unsigned remount_generation, remount_at;
    int remount_pending;
} published;
static struct {
    unsigned reported;
    unsigned char mbr[SECTOR_BYTES];
    int valid;
} boundary;
static int monitor_active;
static unsigned card_epoch;
static struct Fat32VolumeIdentity stock_volume;
static struct SelectorWindow window;
static unsigned window_epoch, previous_buttons;
static unsigned window_opened_at;
static int wait_for_media, refresh_catalog;
static int pad_armed;
static unsigned window_revision, drawn_revision;
static struct {
    struct Fat32VolumeIdentity previous, target;
    unsigned epoch;
    int pending;
    int progress_visible;
    unsigned visible_since;
} change;

static uint32_t inst(unsigned prefix, uintptr_t address)
{
    return prefix | ((address >> 2) & 0x03ffffff);
}

static int user_address(uintptr_t address, unsigned bytes)
{
    return !(address & 3) && address >= 0x08800000u && address <= 0x0c000000u - bytes;
}

int partition_slot_read(void *storage, uint32_t lba, unsigned char *out)
{
    int result;
    return partition_slot_current() && !stock_read_sector(storage, lba, out, &result, NULL) &&
           result == SECTOR_BYTES && partition_slot_current();
}

static void forget_changed_card(void)
{
    if (!monitor_active || partition_slot_current())
        return;
    if (stock_volume.sectors || boundary.valid)
        ++card_epoch;
    boundary.valid = 0;
    stock_volume.sectors = 0;
    if (selector_mount_release_removed_card() && partition_slot_stop())
        monitor_active = 0;
}

static int read_snapshot(struct ProxMemoryStickCatalog *found,
                         struct Fat32VolumeIdentity *active)
{
    unsigned char mbr[SECTOR_BYTES] __attribute__((aligned(64)));
    unsigned char sample[SECTOR_BYTES] __attribute__((aligned(64)));
    unsigned char checked[SECTOR_BYTES] __attribute__((aligned(64)));
    uint32_t reported, span;
    int passed = 0;
    int media = selector_mount_raw_media();
    int owns_media = media < 0;
    if (owns_media)
        media = sceIoOpen("msstor:", PSP_O_RDONLY, 0);
    if (media < 0) {
        return 0;
    }
    if (sceIoIoctl(media, RAW_CAPACITY, NULL, 0, &reported, sizeof(reported)) < 0 || !reported)
        goto done;
    struct StockReader session;
    if (stock_reader_init(&session, reported))
        goto done;

    forget_changed_card();
    if (!monitor_active) {
        selector_reader = session;
        selector_card_changed = 0;
        if (partition_slot_start() < 0) {
            partition_slot_stop();
            goto done;
        }
        monitor_active = 1;
    }
    if (!partition_slot_current() || selector_reader.reported_blocks != reported ||
        selector_reader.text != session.text || selector_reader.data != session.data)
        goto done;
    if (!partition_slot_read(&selector_reader, 0, mbr) || !prox_ms_mbr_span(mbr, MAX_CARD_SECTORS, &span))
        goto done;
    int known = boundary.valid && boundary.reported == reported &&
                !memcmp(boundary.mbr, mbr, sizeof(mbr));
    if (span > reported && !known) {
        int status = 0;
        struct StockReadTrace trace;
        if (selector_mount_backing_active() || !partition_slot_read(&selector_reader, span - 1, sample) ||
            stock_read_sector(&selector_reader, span, checked, &status, &trace) ||
            (uint32_t)status != 0x8022008au || trace.calls != 1 ||
            (uint32_t)trace.last_result != 0x8022008au ||
            !partition_slot_read(&selector_reader, span - 1, checked) || memcmp(sample, checked, sizeof(sample)))
            goto done;
    }
    if (!sony_fat_stock_boot_identity(active))
        goto done;
    if (!prox_ms_read_catalog(partition_slot_read, &selector_reader, span, found))
        goto done;
    passed = partition_slot_read(&selector_reader, 0, checked) && !memcmp(mbr, checked, sizeof(mbr));
    if (passed) {
        memcpy(boundary.mbr, mbr, sizeof(mbr));
        boundary.reported = reported;
        boundary.valid = 1;
        if (!selector_mount_backing_active())
            stock_volume = *active;
    }
done:
    if (owns_media && sceIoClose(media)) {
        passed = 0;
    }
    return passed;
}

static int system_param(int parameter, int fallback)
{
    int (*read_parameter)(int, int *) = (void *)sctrlHENFindFunction("sceUtility_Driver", "sceUtility", 0xa5da2406);
    int value;
    return read_parameter && read_parameter(parameter, &value) >= 0 ? value : fallback;
}

static unsigned append_ascii(uint16_t *out, unsigned offset, const char *ascii)
{
    while (*ascii && offset < SELECTOR_TEXT_UNITS - 1)
        out[offset++] = (unsigned char)*ascii++;
    out[offset] = 0;
    return offset;
}

static void set_window_state(enum SelectorWindowState state)
{
    window.state = state;
    ++window_revision;
}

static void publish_snapshot(const struct ProxMemoryStickCatalog *catalog, unsigned active, unsigned generation)
{
    published.catalog = *catalog;
    published.active = active;
    published.generation = generation;
    published.verified_epoch = card_epoch;
    published.remount_pending = 0;
    published.state = CATALOG_READY;
}

static void handle_window_input(unsigned held)
{
    unsigned pressed = held & ~previous_buttons;
    previous_buttons = held;
    if (!pad_armed) {
        pad_armed = held == 0;
        return;
    }
    unsigned confirm = window.circle_confirm ? SELECTOR_PAD_CIRCLE : SELECTOR_PAD_CROSS;
    unsigned cancel = window.circle_confirm ? SELECTOR_PAD_CROSS : SELECTOR_PAD_CIRCLE;
    if (held & cancel)
        return;
    if (pressed & SELECTOR_PAD_UP) {
        window_revision += selector_window_navigate(&window, SELECTOR_PREVIOUS);
    } else if (pressed & SELECTOR_PAD_DOWN) {
        window_revision += selector_window_navigate(&window, SELECTOR_NEXT);
    } else if ((pressed & confirm) && selector_window_navigate(&window, SELECTOR_CONFIRM)) {
        if (card_epoch != window_epoch || selector_card_changed) {
            window.catalog.count = 0;
            window.detail = 34;
            set_window_state(WINDOW_UNAVAILABLE);
            return;
        }
        change.epoch = window_epoch;
        change.previous = window.catalog.volumes[window.active];
        change.target = window.catalog.volumes[window.selected];
        window.target = change.target;
        window.target_index = window.selected;
        change.pending = 1;
        change.progress_visible = 0;
        window.detail = 0;
        set_window_state(WINDOW_CHANGING);
    }
}

static int catalog_matches_card(void)
{
    return published.catalog.count && published.verified_epoch == card_epoch && !selector_card_changed;
}

static int remount_notification(unsigned generation, unsigned now)
{
    return published.remount_pending && now - published.remount_at < MEDIA_WAIT_US &&
           generation - published.generation <= published.remount_generation - published.generation;
}

static int catalog_availability(unsigned generation, int ready, unsigned now)
{
    int same_card = catalog_matches_card();
    int known_card = same_card && published.catalog.count > 1;
    if (same_card && published.state == CATALOG_READY && remount_notification(generation, now))
        return (int)published.catalog.count;
    if (!ready) {
        int startup = !selector_card_changed && now - installed_at < MEDIA_WAIT_US;
        return known_card || startup ? SELECTOR_CATALOG_PENDING : -1;
    }
    if (published.generation != generation || published.state == CATALOG_PENDING)
        return SELECTOR_CATALOG_PENDING;
    /* A failed refresh on a known card can be retried from the XMB entry.
       Only a fresh successful scan can enable partition selection. */
    if (published.state == CATALOG_FAILED && known_card)
        return SELECTOR_CATALOG_PENDING;
    return same_card && published.state == CATALOG_READY ? (int)published.catalog.count : -1;
}

int proxPartitionSelectorRequest(unsigned command, unsigned key, unsigned index)
{
    if (!application || key != cookie || command > SELECTOR_PROGRESS_SHOWN)
        return -1;
    unsigned level = sceKernelGetUserLevel();
    if (level != XMB_USER_LEVEL || command == SELECTOR_OBSERVE)
        return -1;
    int result = -1, publish_text = 0;
    struct SelectorWindow snapshot;
    unsigned irq = pspSdkDisableInterrupts();
    unsigned generation = *media_generation;
    if (command == SELECTOR_CLOSE_WINDOW) {
        change.pending = 0;
        set_window_state(WINDOW_CLOSED);
        result = 0;
    } else if (command == SELECTOR_PROGRESS_SHOWN && window.state == WINDOW_CHANGING && change.pending) {
        if (!change.progress_visible) {
            change.visible_since = sceKernelGetSystemTimeLow();
            change.progress_visible = 1;
        }
        result = 0;
    } else if (command == SELECTOR_DISMISS_NOTICE && selector_window_view(&window) == SELECTOR_NOTICE) {
        int can_return = window.catalog.count > 1 && window_epoch == card_epoch && !selector_card_changed &&
                         (window.state == WINDOW_RECOVERED || window.state == WINDOW_BLOCKED);
        window.detail = 0;
        window.target.sectors = 0;
        previous_buttons = 0;
        pad_armed = 0;
        set_window_state(can_return ? WINDOW_READY : WINDOW_CLOSED);
        result = can_return;
    } else if (command == SELECTOR_MOUNT_NOTICE) {
        result = !selector_card_changed && (window.state == WINDOW_CHANGING || window.state == WINDOW_READING);
    } else if (command == SELECTOR_WINDOW_PAD && window.state != WINDOW_CLOSED) {
        handle_window_input(index & SELECTOR_PAD_KEYS);
        unsigned cancel = window.circle_confirm ? SELECTOR_PAD_CROSS : SELECTOR_PAD_CIRCLE;
        result = pad_armed && window.state != WINDOW_CHANGING && window.state != WINDOW_READING ? (int)cancel : 0;
    } else if (command == SELECTOR_WINDOW_FRAME && window.state != WINDOW_CLOSED) {
        if (drawn_revision != window_revision) {
            drawn_revision = window_revision;
            snapshot = window;
            publish_text = 1;
        }
        result = 0;
    } else if (window.state == WINDOW_CLOSED &&
               (command == SELECTOR_AVAILABLE || command == SELECTOR_OPEN_WINDOW)) {
        int ready = *media_status == MEDIA_READY;
        unsigned now = sceKernelGetSystemTimeLow();
        int availability = catalog_availability(generation, ready, now);
        if (command == SELECTOR_AVAILABLE) {
            result = availability;
        } else {
            window.catalog.count = 0;
            window.active = 0;
            window.selected = 0;
            if (availability > 1) {
                window.catalog = published.catalog;
                window.active = published.active;
                window.selected = published.active;
            }
            window.detail = 0;
            window.target.sectors = 0;
            window_epoch = card_epoch;
            window_opened_at = now;
            previous_buttons = 0;
            pad_armed = 0;
            wait_for_media = !ready && availability == SELECTOR_CATALOG_PENDING;
            refresh_catalog = ready && availability == SELECTOR_CATALOG_PENDING && published.state == CATALOG_FAILED;
            if (availability > 1)
                set_window_state(WINDOW_READY);
            else if (availability == 1)
                set_window_state(WINDOW_SINGLE);
            else if (availability == -1)
                set_window_state(ready ? WINDOW_SCAN_FAILED : WINDOW_UNAVAILABLE);
            else
                set_window_state(WINDOW_LOADING);
            result = 0;
        }
    }
    pspSdkEnableInterrupts(irq);
    if (publish_text) {
        int k1 = pspSdkSetK1(0);
        result = (int)selector_window_text(application->ui.body_text, &snapshot);
        pspSdkSetK1(k1);
        enum SelectorView view = selector_window_view(&snapshot);
        result |= view << SELECTOR_FRAME_VIEW_SHIFT;
        if (view == SELECTOR_LIST && snapshot.catalog.count > SELECTOR_VISIBLE_ROWS)
            result |= (snapshot.catalog.count << SELECTOR_FRAME_COUNT_SHIFT) |
                      (selector_window_first(&snapshot) << SELECTOR_FRAME_FIRST_SHIFT);
    }
    return result;
}

static int switch_card_current(void)
{
    return change.epoch == card_epoch && partition_slot_current();
}

static unsigned verify_detached_layout(const struct Fat32VolumeIdentity *previous,
                                       const struct Fat32VolumeIdentity *target)
{
    unsigned char mbr[SECTOR_BYTES] __attribute__((aligned(64)));
    struct ProxMemoryStickCatalog boot_catalog;
    uint32_t span;
    if (!boundary.valid || !prox_ms_mbr_span(boundary.mbr, MAX_CARD_SECTORS, &span))
        return 0;
    for (unsigned attempt = 0; attempt < 3 && switch_card_current(); ++attempt) {
        if (partition_slot_read(&selector_reader, 0, mbr) && !memcmp(boundary.mbr, mbr, sizeof(mbr)) &&
            prox_ms_read_boot_catalog(partition_slot_read, &selector_reader, span, &boot_catalog) &&
            partition_slot_read(&selector_reader, 0, mbr) && !memcmp(boundary.mbr, mbr, sizeof(mbr))) {
            unsigned verified = 0;
            if (prox_ms_find_volume(&boot_catalog, previous) >= 0)
                verified |= SELECTOR_VERIFIED_PREVIOUS;
            if (prox_ms_find_volume(&boot_catalog, target) >= 0)
                verified |= SELECTOR_VERIFIED_TARGET;
            return verified;
        }
        if (attempt < 2)
            sceKernelDelayThread(10000);
    }
    return 0;
}

static enum SelectorWindowState run_change(int can_wait)
{
    struct ProxMemoryStickCatalog found = window.catalog;
    unsigned before = *media_generation;
    unsigned expected = remount_notification(before, sceKernelGetSystemTimeLow())
                      ? published.remount_generation : before;
    enum SelectorMountResult result = SELECTOR_MOUNT_WAIT;
    unsigned detail = 0;
    if (!switch_card_current())
        detail = 10;
    else if (!boundary.valid || !stock_volume.sectors || prox_ms_find_volume(&found, &stock_volume) < 0 ||
             prox_ms_find_volume(&found, &change.previous) < 0 || prox_ms_find_volume(&found, &change.target) < 0) {
        detail = 13;
        result = SELECTOR_MOUNT_BUSY;
    } else
        result = selector_mount_change(&change.previous, &change.target, &stock_volume, verify_detached_layout, &detail);

    /* Retry only checks that can fail before the previous mount is detached. */
    if (result == SELECTOR_MOUNT_WAIT && can_wait && switch_card_current())
        return WINDOW_CHANGING;
    if (result == SELECTOR_MOUNT_WAIT)
        result = SELECTOR_MOUNT_BUSY;
    unsigned progress_age = sceKernelGetSystemTimeLow() - change.visible_since;
    if (progress_age < PROGRESS_MIN_US)
        sceKernelDelayThread(PROGRESS_MIN_US - progress_age);
    int verified = result == SELECTOR_MOUNT_OK || result == SELECTOR_MOUNT_RECOVERED;
    int selected = verified && switch_card_current() ? prox_ms_find_volume(&found,
                       result == SELECTOR_MOUNT_OK ? &change.target : &change.previous) : -1;
    unsigned irq = pspSdkDisableInterrupts();
    change.pending = 0;
    if (selected >= 0 && !selector_card_changed && change.epoch == card_epoch) {
        /* The FAT transaction has verified the active volume. XMB status can
           continue to report logical removal/insertion while it redraws. */
        unsigned current_generation = *media_generation;
        publish_snapshot(&found, (unsigned)selected, current_generation);
        /* Sony emits one XMB notification for removal and one for insertion.
           The physical slot monitor still detects an actual card change. */
        published.remount_generation = expected + 2;
        published.remount_at = sceKernelGetSystemTimeLow();
        published.remount_pending = result == SELECTOR_MOUNT_OK &&
                                    current_generation - before <= published.remount_generation - before;
        if (window.state == WINDOW_CHANGING) {
            window.catalog = found;
            window.active = (unsigned)selected;
            window.selected = (unsigned)selected;
            window.detail = detail;
            set_window_state(result == SELECTOR_MOUNT_OK ? WINDOW_CHANGED : WINDOW_RECOVERED);
        }
    } else {
        published.remount_pending = 0;
        published.state = CATALOG_PENDING;
        if (window.state == WINDOW_CHANGING) {
            window.detail = detail ? detail : 34;
            window.state = WINDOW_READING;
        }
    }
    pspSdkEnableInterrupts(irq);
    switch (result) {
        case SELECTOR_MOUNT_BUSY: return WINDOW_BLOCKED;
        default: return WINDOW_UNAVAILABLE;
    }
}

static void run_scanner(void)
{
    unsigned last_generation = 0, failures = 0, retry = 0, mount_wait = 0;
    unsigned retry_delay = MIN_RETRY_POLLS;
    int scanned = 0, last_ready = 0;
    enum SelectorWindowState after_switch = WINDOW_READY;
    for (;;) {
        forget_changed_card();
        unsigned irq = pspSdkDisableInterrupts();
        unsigned generation = *media_generation;
        enum SelectorWindowState state = window.state;
        unsigned status = *media_status;
        int ready = status == MEDIA_READY;
        int same_catalog_card = catalog_matches_card();
        int expected = same_catalog_card && remount_notification(generation, sceKernelGetSystemTimeLow());
        if (expected) {
            published.generation = generation;
            if (ready && generation == published.remount_generation)
                published.remount_pending = 0;
        } else {
            published.remount_pending = 0;
            if (ready != last_ready || generation != last_generation ||
                (published.state == CATALOG_READY && !same_catalog_card)) {
                published.state = CATALOG_PENDING;
                scanned = 0;
                failures = 0;
                retry = 0;
                retry_delay = MIN_RETRY_POLLS;
            }
        }
        if (state == WINDOW_LOADING && wait_for_media && ready) {
            wait_for_media = 0;
            window_epoch = card_epoch;
        }
        if (state != WINDOW_CLOSED && state != WINDOW_CHANGING && state != WINDOW_READING &&
            state != WINDOW_UNAVAILABLE && !(state == WINDOW_LOADING && wait_for_media) &&
            (card_epoch != window_epoch || selector_card_changed)) {
            window.catalog.count = 0;
            window.detail = 34;
            set_window_state(WINDOW_UNAVAILABLE);
            state = WINDOW_UNAVAILABLE;
        }
        if (state == WINDOW_LOADING && wait_for_media &&
            sceKernelGetSystemTimeLow() - window_opened_at >= MEDIA_WAIT_US) {
            wait_for_media = 0;
            set_window_state(WINDOW_UNAVAILABLE);
        }
        int fresh_scan = ready && state == WINDOW_LOADING && refresh_catalog;
        if (fresh_scan) {
            refresh_catalog = 0;
            failures = 0;
            retry_delay = MIN_RETRY_POLLS;
        }
        unsigned progress_age = change.progress_visible ? sceKernelGetSystemTimeLow() - change.visible_since : 0;
        int can_wait = progress_age < SWITCH_WAIT_US;
        int switch_now = change.pending && change.progress_visible;
        pspSdkEnableInterrupts(irq);
        last_generation = generation;
        last_ready = ready;

        if (switch_now) {
            after_switch = run_change(can_wait);
            if (after_switch == WINDOW_CHANGING) {
                sceKernelDelayThread(WORKER_POLL_US);
                continue;
            }
            mount_wait = 20;
            scanned = published.remount_pending;
            failures = 0;
            retry = 0;
            retry_delay = MIN_RETRY_POLLS;
            continue;
        }
        if (!ready && state == WINDOW_READING && !mount_wait) {
            irq = pspSdkDisableInterrupts();
            window.catalog.count = 0;
            if (!window.detail)
                window.detail = 36;
            set_window_state(WINDOW_UNAVAILABLE);
            pspSdkEnableInterrupts(irq);
        }
        if (ready && state != WINDOW_CHANGING &&
            (fresh_scan || state == WINDOW_READING || !scanned ||
             (failures && failures < CATALOG_ATTEMPTS && !retry))) {
            struct ProxMemoryStickCatalog found;
            struct Fat32VolumeIdentity active;
            int selected = read_snapshot(&found, &active) ? prox_ms_find_volume(&found, &active) : -1;
            irq = pspSdkDisableInterrupts();
            if (*media_status == MEDIA_READY && *media_generation == generation) {
                int exhausted = selected < 0 && failures + 1 >= CATALOG_ATTEMPTS;
                if (selected >= 0) {
                    publish_snapshot(&found, (unsigned)selected, generation);
                } else {
                    published.generation = generation;
                    /* A scheduled retry is still part of the current scan. */
                    published.state = exhausted ? CATALOG_FAILED : CATALOG_PENDING;
                }
                enum SelectorWindowState current = window.state;
                if ((current == WINDOW_LOADING && !wait_for_media) ||
                    (current == WINDOW_READING && state == WINDOW_READING)) {
                    int same_card = window_epoch == card_epoch && !selector_card_changed;
                    if (selected >= 0 && same_card) {
                        window.catalog = found;
                        window.active = (unsigned)selected;
                        window.selected = (unsigned)selected;
                        if (current == WINDOW_LOADING) {
                            refresh_catalog = 0;
                            if (found.count < 2)
                                window.catalog.count = 0;
                            set_window_state(found.count > 1 ? WINDOW_READY : WINDOW_SINGLE);
                        } else {
                            set_window_state(after_switch);
                        }
                    } else if (!same_card || (current == WINDOW_LOADING ? exhausted : !mount_wait)) {
                        window.catalog.count = 0;
                        if (current == WINDOW_READING && !window.detail)
                            window.detail = same_card ? 36 : 34;
                        set_window_state(same_card && current == WINDOW_LOADING ? WINDOW_SCAN_FAILED : WINDOW_UNAVAILABLE);
                    }
                }
                scanned = 1;
                if (selected < 0) {
                    ++failures;
                    retry = retry_delay;
                    if (retry_delay < MAX_RETRY_POLLS)
                        retry_delay *= 2;
                } else {
                    failures = 0;
                    retry = 0;
                    retry_delay = MIN_RETRY_POLLS;
                }
            }
            pspSdkEnableInterrupts(irq);
        }
        if (retry)
            --retry;
        if (mount_wait)
            --mount_wait;
        sceKernelDelayThread(WORKER_POLL_US);
    }
}

static uintptr_t media_word(const uint32_t *code, uintptr_t data, unsigned getter, unsigned expected)
{
    const uint32_t *words = code + getter / 4;
    uintptr_t address = (words[0] << 16) + (int16_t)words[2];
    return (words[0] >> 16) == 0x3c03 && words[1] == 0x03e00008 &&
           (words[2] >> 16) == 0x8c62 && address == data + expected ? address : 0;
}

static int prepare_native_dialog(const uint32_t *code, uintptr_t base, uintptr_t data,
                                 struct SelectorNativeDialog *dialog, uintptr_t *copy_wide,
                                 uintptr_t *set_text, struct SelectorNativeScrollbar *scrollbar,
                                 struct SelectorNativeGuides *guides)
{
    uintptr_t slot = (code[0x1580c / 4] << 16) + (int16_t)code[0x15824 / 4];
    if (code[0x15828 / 4] != inst(0x0c000000u, base + XMB_FIND_OWNER) ||
        (code[0x1580c / 4] >> 16) != 0x3c02u || (code[0x15824 / 4] >> 16) != 0x8c44u ||
        slot != data + XMB_RESOURCE_DATA || code[XMB_OWNER_NAME / 4] != 0x00004941u)
        return 0;
    uintptr_t paf_address = (uintptr_t)sceKernelFindModuleByName("scePaf_Module");
    uintptr_t gui_address = (uintptr_t)sceKernelFindModuleByName("sceVshCommonGui_Module");
    if ((paf_address | gui_address) & 3u || paf_address < 0x88000000u || gui_address < 0x88000000u ||
        paf_address > 0x8c000000u - sizeof(SceModule2) || gui_address > 0x8c000000u - sizeof(SceModule2))
        return 0;
    const SceModule2 *paf = (const void *)paf_address, *gui = (const void *)gui_address;
    uintptr_t body = paf->text_addr + PAF_SET_BODY;
    uintptr_t open = sctrlHENFindFunction("sceVshCommonGui_Module", "sceVshCommonGui", 0x0689ba75);
    uintptr_t close = sctrlHENFindFunction("sceVshCommonGui_Module", "sceVshCommonGui", 0xe2beb7b9);
    if (!user_address(paf->text_addr, PAF_COPY_WIDE + 8) || paf->text_size < PAF_COPY_WIDE + 8 ||
        gui->text_size < GUI_CLOSE + 8 || !user_address(open, 8) || !user_address(close, 8) ||
        open != gui->text_addr + GUI_OPEN || close != gui->text_addr + GUI_CLOSE)
        return 0;
    const uint32_t *gui_code = (const void *)gui->text_addr;
    if (gui_code[0x900 / 4] != 0xac450004 || gui_code[0xf60 / 4] != 0x8ca20004)
        return 0;
    uintptr_t confirm = sctrlHENFindFunction("sceVshCommonGui_Module", "sceVshCommonGui", 0xc77db3be);
    uintptr_t back = sctrlHENFindFunction("sceVshCommonGui_Module", "sceVshCommonGui", 0xf708c5e4);
    if (confirm == gui->text_addr + GUI_CONFIRM_GUIDE && back == gui->text_addr + GUI_BACK_GUIDE &&
        gui_code[0x25c / 4] == 0x8c4200a8 && gui_code[0x2bc / 4] == 0x8c4200ac) {
        guides->set_confirm = (void *)confirm;
        guides->set_back = (void *)back;
        /* CommonGui obtains the system's localized words and replaces the
           current guide text, returning an owned copy for restoration. */
        uintptr_t accept_label = sctrlHENFindFunction("sceVshCommonGui_Module", "sceVshCommonGui", 0xd45db4ff);
        uintptr_t back_label = sctrlHENFindFunction("sceVshCommonGui_Module", "sceVshCommonGui", 0x02caa147);
        uintptr_t replace_confirm = sctrlHENFindFunction("sceVshCommonGui_Module", "sceVshCommonGui", 0x8f16588e);
        uintptr_t replace_back = sctrlHENFindFunction("sceVshCommonGui_Module", "sceVshCommonGui", 0x8cf6d61a);
        if (accept_label == gui->text_addr + GUI_ACCEPT_LABEL && back_label == gui->text_addr + GUI_BACK_LABEL &&
            replace_confirm == gui->text_addr + GUI_REPLACE_CONFIRM_LABEL &&
            replace_back == gui->text_addr + GUI_REPLACE_BACK_LABEL &&
            gui_code[0x414 / 4] == 0x8c4200b8 && gui_code[0x4a4 / 4] == 0x8c4200bc &&
            code[XMB_RELEASE_WIDE / 4] == 0x27bdfff0 && code[0x3e074 / 4] == 0x8c830000 &&
            code[0x3e080 / 4] == inst(0x0c000000u, base + 0x3f4d8)) {
            guides->confirm_label = (void *)accept_label;
            guides->back_label = (void *)back_label;
            guides->replace_confirm_label = (void *)replace_confirm;
            guides->replace_back_label = (void *)replace_back;
            guides->release_label = (void *)(base + XMB_RELEASE_WIDE);
        }
    }
    const uint32_t *setter = (const void *)body;
    *copy_wide = paf->text_addr + PAF_COPY_WIDE;
    *set_text = paf->text_addr + PAF_SET_TEXT;
    if (setter[0] != 0x27bdfff0 || setter[4] != inst(0x0c000000u, *copy_wide) ||
        setter[5] != 0x248400d8 || setter[6] != inst(0x0c000000u, paf->text_addr + PAF_LAYOUT_BODY))
        return 0;
    const uint32_t *widget = (const void *)(paf->text_addr + PAF_BODY_TEXT_CALL);
    const uint32_t *text_method = (const void *)*set_text;
    if (widget[0] != 0x8e24008c || widget[1] != 0x240600c9 || widget[2] != 0x8c830000 ||
        widget[3] != 0x8c6200b4 || widget[4] != 0x0040f809 || widget[5] != 0x262500d8 ||
        text_method[0] != 0x30c3ffff || text_method[1] != 0x27bdffc0)
        *set_text = 0;
    uintptr_t paf_base = paf->text_addr;
    const uint32_t *scroll = (const void *)(paf_base + PAF_SCROLL_UPDATE);
    const uint32_t *constructor = (const void *)(paf_base + PAF_SCROLL_METHODS);
    uintptr_t methods = (constructor[0] << 16) + (int16_t)constructor[1];
    if ((constructor[0] >> 16) == 0x3c02 && (constructor[1] >> 16) == 0x2442 &&
        constructor[3] == 0xae220000 && user_address(methods, 4) &&
        scroll[0] == inst(0x0c000000u, paf_base + PAF_SCROLL_TOTAL) &&
        scroll[3] == inst(0x0c000000u, paf_base + PAF_SCROLL_VISIBLE) &&
        scroll[6] == inst(0x0c000000u, paf_base + PAF_SCROLL_POSITION) &&
        scroll[11] == 0xa06201fe && scroll[12] == 0xa06201fd &&
        scroll[13] == inst(0x0c000000u, paf_base + PAF_SCROLL_REFRESH)) {
        *scrollbar = (struct SelectorNativeScrollbar){methods, (void *)(paf_base + PAF_SCROLL_TOTAL),
            (void *)(paf_base + PAF_SCROLL_VISIBLE), (void *)(paf_base + PAF_SCROLL_POSITION),
            (void *)(paf_base + PAF_SCROLL_REFRESH), SELECTOR_VISIBLE_ROWS};
    }
    *dialog = (struct SelectorNativeDialog){
        .find_owner = (void *)(base + XMB_FIND_OWNER), .open = (void *)open, .close = (void *)close,
        .set_body = (void *)body, .resource = (const void *const volatile *)slot,
        .owner_name = (const char *)(base + XMB_OWNER_NAME),
    };
    return 1;
}

static int install(const SceModule2 *vsh)
{
    uintptr_t base = vsh->text_addr;
    uintptr_t data = vsh->segmentaddr[1];
    if (!user_address(base, XMB_OWNER_NAME + 4) || !user_address(data, XMB_GENERATION_DATA + 4) ||
        vsh->nsegment < 2 || vsh->segmentaddr[0] != base || vsh->segmentsize[0] < XMB_OWNER_NAME + 4 ||
        vsh->segmentsize[1] < XMB_GENERATION_DATA + 4) {
        return 0;
    }
    uint32_t *code = (void *)base;
    uintptr_t status = media_word(code, data, XMB_STATUS, XMB_STATUS_DATA);
    uintptr_t generation = media_word(code, data, XMB_GENERATION, XMB_GENERATION_DATA);
    uint32_t last_high = code[0x303f8 / 4], last_low = code[0x30400 / 4];
    uintptr_t previous_item = (last_high << 16) + (int16_t)last_low;
    if (!status || !generation || (last_high >> 16) != 0x3c05 || (last_low >> 16) != 0x8ca2 ||
        previous_item != data + XMB_LAST_CONTEXT_DATA || code[XMB_CLOSE_CONTEXT / 4] != 0x27bdfff0 ||
        code[0x303dc / 4] != 0xa102014f || code[0x30998 / 4] != 0xa060014f) {
        return 0;
    }
    for (unsigned i = 0; i < sizeof(patches) / sizeof(patches[0]); ++i) {
        const struct XmbPatch *patch = &patches[i];
        uint32_t delay = code[patch->call / 4 + 1];
        if (patch->call == 0x30380 || patch->call == 0x30410 || patch->call == 0x1c944)
            delay = (delay & 0xffff0000) | (patch->delay & 0xffff);
        if (code[patch->call / 4] != inst(0x0c000000u, base + patch->original) || delay != patch->delay) {
            return 0;
        }
    }
    int (*set_selection)(void *, int) = (void *)sctrlHENFindFunction("scePaf_Module", "scePaf", 0x02119936);
    unsigned request = sctrlKernelQuerySystemCall(proxPartitionSelectorRequest);
    if (!set_selection) {
        return 0;
    }
    if (request > 0xfffff) {
        return 0;
    }
    if (!sony_mkdir_ram_check()) {
        return 0;
    }
    struct SelectorNativeDialog dialog;
    struct SelectorNativeScrollbar scrollbar = {0};
    struct SelectorNativeGuides guides = {0};
    uintptr_t copy_wide, set_text;
    if (!prepare_native_dialog(code, base, data, &dialog, &copy_wide, &set_text, &scrollbar, &guides)) {
        return 0;
    }
    typedef int (*Alloc)(int, const char *, int, unsigned, void *);
    typedef void *(*Head)(int);
    typedef int (*Free)(int);
    Alloc allocate = (void *)sctrlHENFindFunction("sceSystemMemoryManager", "SysMemForKernel", 0x237dbd4f);
    Head head = (void *)sctrlHENFindFunction("sceSystemMemoryManager", "SysMemForKernel", 0x9d9a5ba1);
    Free release = (void *)sctrlHENFindFunction("sceSystemMemoryManager", "SysMemForKernel", 0xb6d61d02);
    if (!allocate || !head || !release) {
        return 0;
    }
    int block = allocate(2, "PRO-X partition selector UI", PSP_SMEM_High, sizeof(struct SelectorAllocation), NULL);
    if (block < 0) {
        return 0;
    }
    uintptr_t address = (uintptr_t)head(block);
    if (!user_address(address, sizeof(struct SelectorAllocation))) {
        release(block);
        return 0;
    }
    struct SelectorAllocation *user = (void *)address;
    memset(user, 0, sizeof(*user));
    memcpy(user->image, selector_ui_code, sizeof(selector_ui_code));
    user->request[0] = 0x03e00008;
    user->request[1] = (request << 6) | 0x0c;
    installed_at = sceKernelGetSystemTimeLow();
    cookie = installed_at | 1u;
    media_status = (const volatile uint32_t *)status;
    media_generation = (const volatile uint32_t *)generation;
    user->ui = (struct PartitionSelectorUi){
        .request = (void *)user->request, .current_item = (void *)(base + XMB_CURRENT_ITEM),
        .has_options = (void *)(base + XMB_HAS_CONTEXT),
        .close_context = (void *)(base + XMB_CLOSE_CONTEXT), .stock_frame = (void *)(base + XMB_FRAME),
        .stock_count = (void *)(base + XMB_CONTEXT_COUNT), .stock_rows = (void *)(base + XMB_CONTEXT_ROWS),
        .stock_row = (void *)(base + XMB_CONTEXT_ROW), .stock_text = (void *)(base + XMB_OPTION_TEXT),
        .stock_action = (void *)(base + XMB_ACTION), .stock_set_count = (void *)(base + XMB_SET_COUNT),
        .set_selection = (void *)set_selection, .last_context_item = (void *)previous_item,
        .memory_stick_title = "msgshare_ms", .cookie = cookie, .native = dialog,
        .stock_pad = (void *)(base + XMB_READ_PAD), .stock_notice = (void *)(base + XMB_NOTICE),
        .copy_body = (void *)copy_wide, .set_text = (void *)set_text,
        .scrollbar = scrollbar,
        .guides = guides,
    };
    user->ui.native.result = (void *)((uintptr_t)user->image + SELECTOR_UI_DIALOG_RESULT);
    window.spanish = system_param(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, PSP_SYSTEMPARAM_LANGUAGE_ENGLISH) ==
                     PSP_SYSTEMPARAM_LANGUAGE_SPANISH;
    window.circle_confirm = system_param(PSP_SYSTEMPARAM_ID_INT_UNKNOWN, 1) == 0;
    unsigned title = append_ascii(user->ui.option_text, 0, window.spanish ? "Cambiar partici" : "Switch Partition");
    if (window.spanish) {
        user->ui.option_text[title++] = 0x00f3;
        append_ascii(user->ui.option_text, title, "n");
    }
    static const unsigned offsets[HOOK_COUNT] = {SELECTOR_UI_OPEN, SELECTOR_UI_COUNT, SELECTOR_UI_ROWS,
        SELECTOR_UI_ROW, SELECTOR_UI_TEXT, SELECTOR_UI_ACTION, SELECTOR_UI_SET_COUNT, SELECTOR_UI_FRAME,
        SELECTOR_UI_PAD, SELECTOR_UI_NOTICE};
    static const unsigned regs[HOOK_COUNT] = {5, 5, 5, 7, 6, 6, 6, 4, 6, 7};
    for (unsigned index = 0; index < HOOK_COUNT; ++index) {
        unsigned reg = regs[index];
        user->jumps[index][0] = 0x3c000000u | (reg << 16) | (address >> 16);
        user->jumps[index][1] = 0x34000000u | (reg << 21) | (reg << 16) | (address & 0xffff);
        user->jumps[index][2] = inst(0x08000000u, (uintptr_t)user->image + offsets[index]);
    }
    application = user;
    unsigned irq = pspSdkDisableInterrupts();
    for (unsigned i = 0; i < sizeof(patches) / sizeof(patches[0]); ++i) {
        const struct XmbPatch *patch = &patches[i];
        code[patch->call / 4] = inst(0x0c000000u, (uintptr_t)user->jumps[patch->hook]);
    }
    sceKernelDcacheWritebackInvalidateAll();
    sceKernelIcacheInvalidateAll();
    pspSdkEnableInterrupts(irq);
    return 1;
}

static int start_worker(SceSize size, void *args)
{
    (void)size;
    (void)args;
    for (unsigned attempt = 0; attempt < 200; ++attempt) {
        uintptr_t address = (uintptr_t)sceKernelFindModuleByName("vsh_module");
        if (!(address & 3) && address >= 0x88000000u && address <= 0x8c000000u - sizeof(SceModule2) &&
            sceKernelFindModuleByName("scePaf_Module") && sceKernelFindModuleByName("sceVshCommonGui_Module")) {
            if (!install((const void *)address))
                return -1;
            run_scanner();
            return 0;
        }
        sceKernelDelayThread(50000);
    }
    return -1;
}

void prox_schedule_partition_selector(void)
{
    static int started;
    if (started || sceKernelDevkitVersion() != 0x06060110 || sceKernelGetModel() != 1)
        return;
    SceUID thread = sceKernelCreateThread("PRO-X partition selector", start_worker, 35, 0x6000, 0, NULL);
    if (thread < 0)
        return;
    started = 1;
    if (sceKernelStartThread(thread, 0, NULL) < 0) {
        sceKernelDeleteThread(thread);
        started = 0;
    }
}

int prox_partition_selection_owns_mount(void)
{
    return change.pending || selector_mount_backing_active();
}
