/* GPL-3.0-or-later */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "memory_stick_format_text.h"
#include "memory_stick_format_ui.h"

enum { COOKIE = 41, GENERATION = 53 };
static struct ProxFormatUi ui;
static int scan_result, action_result, worker_result;
static unsigned actions[PROX_FORMAT_RESTART + 1], panels, dialogs, errors, workers, finishes, warnings, closing;
static unsigned ready_notices, restart_errors, stock_completions, guide_shows;
static int back_guide = 1, restart_handle = 204;
static int contains(const uint16_t *text, const uint16_t *needle);
static uint16_t restart_warning[PROX_FORMAT_RESTART_UNITS], restart_notice[PROX_FORMAT_RESTART_UNITS];
static uint16_t restart_error[PROX_FORMAT_RESTART_UNITS];
static unsigned owner, settings;
static int confirm_guide = 1, initial_confirm_guide = 1, checking_handle = 203;
static void *callback_data;
static ProxFormatCallback callback;
static ProxFormatTask run_scan;
static ProxFormatTaskDone done_scan;
static void *scan_data;
static int schedule_ok = 1, job_status;
static uint16_t body[PROX_FORMAT_TEXT_UNITS];
static uint16_t checking[PROX_FORMAT_CHECKING_UNITS];
static unsigned media_status = 2, media_epoch = 9, polls;
static unsigned transition_poll = 2, next_status = 2, next_epoch = 10;

static unsigned read_media_status(void)
{
    return media_status;
}

static unsigned read_media_epoch(void)
{
    return media_epoch;
}

static int delay_us(unsigned microseconds)
{
    assert(microseconds == 100000);
    if (++polls == transition_poll) {
        media_status = next_status;
        media_epoch = next_epoch;
    }
    return 0;
}

static int request(unsigned action, unsigned key, unsigned session)
{
    assert(key == COOKIE && action <= PROX_FORMAT_RESTART);
    assert(session == (action == PROX_FORMAT_QUEUE ? 0 : GENERATION));
    ++actions[action];
    if (action == PROX_FORMAT_QUEUE)
        return GENERATION;
    if (action == PROX_FORMAT_SCAN)
        return scan_result;
    if (action == PROX_FORMAT_RESTART)
        return -1;
    return action == PROX_FORMAT_RUN ? worker_result : action_result;
}

static int dialog(void *context, const struct ProxPafWide *message, int icon,
                  ProxFormatCallback handler, int options, int flags, void *data)
{
    assert(context == &owner && message);
    assert(confirm_guide == initial_confirm_guide);
    if (icon == 3) {
        assert(!handler && !options && !flags && !data);
        assert(message->text == checking && message->length > 20);
        return checking_handle;
    }
    if (icon == 6) {
        assert(options == 4 && flags == 0 && handler == ui.restart_callback);
        assert(data == (void *)(uintptr_t)GENERATION);
        assert(message->text == restart_notice && contains(message->text, u"El sistema debe reiniciarse"));
        ++ready_notices;
        callback = handler;
        callback_data = data;
        return restart_handle;
    }
    if (icon == 2) {
        assert(options == 4 && flags == 0);
        if (message->text == restart_error)
            ++restart_errors;
        else
            ++stock_completions;
        return 205;
    }
    callback = handler;
    callback_data = data;
    if (icon == 5) {
        assert(options == 1 && !flags);
        assert(message->text == body && message->length > 100);
        ++panels;
        return 201;
    }
    assert(!icon && flags == 1);
    assert(options == 0 || options == 4);
    if (!options) {
        assert(message->text == ui.original_text && message->length == 7 && message->text[0] == 'F');
    } else if (ui.extended) {
        assert(message->text == ui.warning_text && contains(message->text, u"Are you sure?"));
        assert(contains(message->text, u"El sistema se reiniciará después del formato."));
    } else {
        assert(message->length == 13 && contains(message->text, u"Are you sure?"));
    }
    ++dialogs;
    return 200;
}

static void *schedule(int queue, ProxFormatTask run, void *data, int priority, int options,
                      ProxFormatTaskDone done)
{
    assert(!queue && run == prox_format_ui_scan && data == &ui && priority == -1 && options == -1);
    assert(done == prox_format_ui_scanned && ui.progress == 203 && !confirm_guide);
    if (!schedule_ok)
        return NULL;
    run_scan = run;
    done_scan = done;
    scan_data = data;
    return &ui;
}

static void close_dialog(int handle)
{
    assert(handle == 203 && !confirm_guide);
    ++closing;
}

static int set_confirm_guide(int visible)
{
    if (ui.progress == 203)
        assert(!visible);
    int previous = confirm_guide;
    confirm_guide = visible;
    return previous;
}

static int set_back_guide(int visible)
{
    int previous = back_guide;
    back_guide = visible;
    return previous;
}

static void show_guide(void)
{
    ++guide_shows;
    confirm_guide = 0;
    back_guide = 1;
}

static void restart_callback(int choice, void *data)
{
    prox_format_ui_restart_result(choice, data, &ui);
}

static int error(void *context, int code, ProxFormatCallback handler, void *data)
{
    assert(context == &owner && handler == ui.after_error && !data);
    assert(confirm_guide == initial_confirm_guide && (code == PROX_FORMAT_UNAVAILABLE || code == PROX_FORMAT_NO_ACCESS));
    ++errors;
    return 202;
}

static void finish_warning(int choice, void *data)
{
    assert((choice == 0 || choice == -1) && data == &settings);
    ++finishes;
}

static void open_warning(int choice, void *data)
{
    assert((choice == 0 || choice == -1) && data == &settings);
    ++warnings;
    if (!choice) {
        struct ProxPafWide stock = {u"Are you sure?", 13};
        assert(prox_format_ui_warning(&owner, &stock, 0, finish_warning, 4, 1, data, &ui) == 200);
    }
}

static void preview_callback(int choice, void *data)
{
    prox_format_ui_preview_result(choice, data, &ui);
}

static void warning_callback(int choice, void *data)
{
    prox_format_ui_warning_result(choice, data, &ui);
}

static int stock_worker(void)
{
    ++workers;
    return 15;
}

static void begin(int scan)
{
    scan_result = scan;
    uint16_t prompt[] = u"Format?";
    struct ProxPafWide stock = {prompt, 7};
    unsigned scans = actions[PROX_FORMAT_SCAN];
    int scheduled = checking_handle > 0 && schedule_ok;
    assert(prox_format_ui_open(&owner, &stock, 0, open_warning, 0, 1, &settings, &ui) == (scheduled ? 203 : 202));
    assert(actions[PROX_FORMAT_SCAN] == scans);
    for (unsigned i = 0; i < 7; ++i)
        prompt[i] = 0;
    if (scheduled) {
        unsigned closes = closing;
        int result = job_status ? scan_result : run_scan(scan_data);
        assert(closing == closes && ui.progress == 203 && !confirm_guide);
        done_scan(job_status, scan_data, &run_scan, result);
        assert(closing == closes + 1 && !ui.progress && confirm_guide == initial_confirm_guide);
    }
}

static int contains(const uint16_t *text, const uint16_t *needle)
{
    for (; *text; ++text) {
        unsigned i = 0;
        while (needle[i] && text[i] == needle[i])
            ++i;
        if (!needle[i])
            return 1;
    }
    return 0;
}

int main(void)
{
    struct ProxFormatReview review;
    struct MsFormatPreview preview = {
        .media = {.reported_sectors = 163840000, .verified_sectors = 969932800},
    };
    assert(ms_format_layout(preview.media.reported_sectors, preview.media.verified_sectors,
                           &preview.plan) == MS_FORMAT_EXTENDED);
    assert(prox_format_review_open(&review, GENERATION, &preview));
    unsigned chars = prox_format_text(&review, 3, body, PROX_FORMAT_TEXT_UNITS);
    assert(chars > 100 && !body[chars]);
    assert(contains(body, u"Capacidad: 462,50 GiB"));
    assert(contains(body, u"Particiones FAT32: 6") && contains(body, u"Partición 6:") && contains(body, u"1 TB"));
    uint16_t short_text[8];
    assert(!prox_format_text(&review, 3, short_text, 8) && !short_text[0]);
    unsigned progress_chars = prox_format_checking_text(3, checking);
    assert(progress_chars > 20 && contains(checking, u"Comprobando la Memory Stick..."));

    const uintptr_t media_callbacks[] = {
        [0x88 / 4] = (uintptr_t)read_media_status,
        [0x98 / 4] = (uintptr_t)read_media_epoch,
    };
    const uintptr_t *media_interface = media_callbacks;
    unsigned warning_length = prox_format_restart_text(3, PROX_RESTART_WARNING, restart_warning);
    unsigned notice_length = prox_format_restart_text(3, PROX_RESTART_NOTICE, restart_notice);
    unsigned error_length = prox_format_restart_text(3, PROX_RESTART_ERROR, restart_error);
    ui = (struct ProxFormatUi){
        .request = request, .dialog = dialog, .schedule = schedule, .close_dialog = close_dialog,
        .error = error, .after_error = finish_warning, .open_warning = open_warning,
        .finish_warning = finish_warning, .native_worker = stock_worker, .preview_callback = preview_callback,
        .warning_callback = warning_callback, .cookie = COOKIE,
        .body = {body, chars}, .checking = {checking, progress_chars},
        .scan = prox_format_ui_scan, .scanned = prox_format_ui_scanned,
        .set_confirm_guide = set_confirm_guide,
        .media_interface = &media_interface, .delay_us = delay_us,
        .restart_warning = {restart_warning, warning_length},
        .restart_notice = {restart_notice, notice_length}, .restart_error = {restart_error, error_length},
        .set_back_guide = set_back_guide, .show_guide = show_guide, .restart_callback = restart_callback,
    };

    begin(PROX_FORMAT_NO_ACCESS);
    assert(!dialogs && !panels && errors == 1);
    begin(GENERATION * 2 + 1);
    assert(panels == 1 && callback == preview_callback);
    callback(-1, callback_data);
    assert(actions[PROX_FORMAT_DISCARD] == 2 && !dialogs && !actions[PROX_FORMAT_RUN] && !ui.session);

    begin(GENERATION * 2 + 1);
    callback(0, (void *)(uintptr_t)(GENERATION - 1));
    assert(!actions[PROX_FORMAT_ADVANCE]);
    callback(0, callback_data);
    assert(actions[PROX_FORMAT_ADVANCE] == 1 && dialogs == 1 && callback == warning_callback && !back_guide);
    assert(!actions[PROX_FORMAT_APPROVE] && !actions[PROX_FORMAT_RUN]);
    callback(-1, callback_data);
    assert(actions[PROX_FORMAT_DISCARD] == 3 && finishes == 1 && !ui.session && back_guide);

    begin(GENERATION * 2 + 1);
    callback(0, callback_data);
    action_result = PROX_FORMAT_UNAVAILABLE;
    callback(0, callback_data);
    assert(!ui.session && errors == 2 && finishes == 1 && !actions[PROX_FORMAT_RUN]);
    action_result = 0;

    begin(GENERATION * 2 + 1);
    callback(0, callback_data);
    callback(0, callback_data);
    assert(ui.session == GENERATION && !actions[PROX_FORMAT_RUN]);
    assert(!prox_format_ui_run(&ui) && !workers && actions[PROX_FORMAT_RUN] == 1 && polls == 2);
    assert(prox_format_ui_run(&ui) == PROX_FORMAT_NO_ACCESS && actions[PROX_FORMAT_RUN] == 1);
    const struct ProxPafWide completion = {u"Format complete", 15};
    assert(ui.restart_session == GENERATION && !actions[PROX_FORMAT_RESTART]);
    assert(prox_format_ui_complete(&owner, &completion, 2, finish_warning, 4, 0, &settings, &ui) == 204);
    assert(ready_notices == 1 && confirm_guide && !back_guide && !actions[PROX_FORMAT_RESTART]);
    prox_format_ui_show_guide(&ui);
    assert(guide_shows == 1 && confirm_guide && !back_guide);
    assert(prox_format_ui_complete(&owner, &completion, 2, finish_warning, 4, 0, &settings, &ui) == 204);
    assert(ready_notices == 1);
    assert(callback == restart_callback);
    callback(-1, callback_data);
    callback(0, (void *)(uintptr_t)(GENERATION - 1));
    assert(ui.restart_dialog == 204 && !actions[PROX_FORMAT_RESTART]);
    callback(0, callback_data);
    restart_callback(0, (void *)(uintptr_t)GENERATION);
    assert(!ui.restart_dialog && !ui.restart_session && restart_errors == 1);
    assert(actions[PROX_FORMAT_RESTART] == 1 && confirm_guide && back_guide);

    begin(GENERATION * 2);
    assert(callback == open_warning);
    callback(0, callback_data);
    callback(0, callback_data);
    worker_result = PROX_FORMAT_NATIVE;
    assert(prox_format_ui_run(&ui) == 15 && workers == 1 && polls == 2);
    assert(prox_format_ui_complete(&owner, &completion, 2, finish_warning, 4, 0, &settings, &ui) == 205);
    assert(stock_completions == 1 && !ui.restart_session && ready_notices == 1);

    job_status = 1;
    begin(GENERATION * 2 + 1);
    assert(errors == 3 && panels == 4 && !ui.session);

    schedule_ok = 0;
    begin(GENERATION * 2 + 1);
    assert(errors == 4 && !ui.progress && !ui.session && actions[PROX_FORMAT_DISCARD] == 5);
    unsigned closes = closing;
    checking_handle = -1;
    schedule_ok = 1;
    begin(GENERATION * 2 + 1);
    assert(errors == 5 && closing == closes && confirm_guide && actions[PROX_FORMAT_DISCARD] == 6);
    initial_confirm_guide = confirm_guide = 0;
    checking_handle = 203;
    begin(PROX_FORMAT_NO_ACCESS);
    assert(!confirm_guide && errors == 6 && closing == closes + 1);

    ui.extended = 1;
    ui.session = GENERATION;
    worker_result = 0;
    polls = 0;
    next_epoch = media_epoch;
    assert(prox_format_ui_run(&ui) == PROX_FORMAT_MEDIA_NOT_READY && polls == 32);
    ui.session = GENERATION;
    polls = 0;
    next_status = 1;
    ++next_epoch;
    assert(prox_format_ui_run(&ui) == PROX_FORMAT_MEDIA_NOT_READY && polls == 32);
    ui.session = GENERATION;
    polls = 0;
    worker_result = PROX_FORMAT_NO_ACCESS;
    assert(prox_format_ui_run(&ui) == PROX_FORMAT_NO_ACCESS && !polls);
    ui.session = GENERATION;
    media_interface = NULL;
    unsigned previous_runs = actions[PROX_FORMAT_RUN], previous_discards = actions[PROX_FORMAT_DISCARD];
    assert(prox_format_ui_run(&ui) == PROX_FORMAT_MEDIA_NOT_READY && !polls);
    assert(actions[PROX_FORMAT_RUN] == previous_runs && actions[PROX_FORMAT_DISCARD] == previous_discards + 1);
    assert(!ui.restart_session && actions[PROX_FORMAT_RESTART] == 1);
    restart_handle = -1;
    ui.restart_session = GENERATION;
    assert(prox_format_ui_complete(&owner, &completion, 2, finish_warning, 4, 0, &settings, &ui) == 205);
    assert(ready_notices == 2 && restart_errors == 2 && !ui.restart_session && !ui.restart_dialog);
    assert(actions[PROX_FORMAT_RESTART] == 1);
    puts("PASS: no Back guide in the extended warning, confirm-only restart with one callback, stock/error paths, and restart failure recovery");
    return 0;
}
