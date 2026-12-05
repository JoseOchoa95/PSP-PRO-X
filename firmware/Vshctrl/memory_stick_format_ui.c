/* GPL-3.0-or-later */
#include "memory_stick_format_ui.h"

enum {
    ACCEPTED = 0, BACK = -1, JOB_COMPLETE = 0,
    PROGRESS = 3, MESSAGE_WITH_CONFIRM_AND_BACK = 5, MESSAGE_WITH_CONFIRM_ONLY = 6,
};
enum {
    MEDIA_STATE = 0x88 / 4, MEDIA_GENERATION = 0x98 / 4, MEDIA_READY = 2,
    MEDIA_WAIT_POLLS = 32, MEDIA_POLL_US = 100000,
};

static inline __attribute__((always_inline)) void close_checking(struct ProxFormatUi *ui)
{
    ui->close_dialog(ui->progress);
    ui->progress = 0;
    ui->set_confirm_guide(ui->saved_confirm_guide);
}

int prox_format_ui_open(void *owner, const struct ProxPafWide *message, int icon,
                        ProxFormatCallback result, int options, int flags, void *settings,
                        struct ProxFormatUi *ui)
{
    if (ui->progress || ui->restart_dialog || result != ui->open_warning || !message || !message->text ||
        message->length >= sizeof(ui->original_text) / sizeof(ui->original_text[0]))
        return PROX_FORMAT_NO_ACCESS;
    unsigned length = message->length;
    for (unsigned i = 0; i < length; ++i)
        ui->original_text[i] = message->text[i];
    ui->original_text[length] = 0;
    ui->original.text = ui->original_text;
    ui->original.length = length;

    int token = ui->request(PROX_FORMAT_QUEUE, ui->cookie, 0);
    if (token < 1)
        return ui->error(owner, PROX_FORMAT_NO_ACCESS, ui->after_error, 0);
    ui->session = (unsigned)token;
    ui->restart_session = 0;
    ui->extended = 0;
    ui->settings = settings;
    ui->owner = owner;
    ui->icon = icon;
    ui->options = options;
    ui->flags = flags;
    ui->progress = ui->dialog(owner, &ui->checking, PROGRESS, 0, 0, 0, 0);
    if (ui->progress > 0) {
        ui->saved_confirm_guide = ui->set_confirm_guide(0);
        if (ui->schedule(0, ui->scan, ui, -1, -1, ui->scanned))
            return ui->progress;
        close_checking(ui);
    }
    ui->progress = 0;
    ui->request(PROX_FORMAT_DISCARD, ui->cookie, ui->session);
    ui->session = 0;
    return ui->error(owner, PROX_FORMAT_NO_ACCESS, ui->after_error, 0);
}

int prox_format_ui_scan(void *data)
{
    struct ProxFormatUi *ui = data;
    return ui->request(PROX_FORMAT_SCAN, ui->cookie, ui->session);
}

void prox_format_ui_scanned(int status, void *data, void *job, int result)
{
    (void)job;
    struct ProxFormatUi *ui = data;
    if (ui->progress <= 0)
        return;
    close_checking(ui);

    if (status == JOB_COMPLETE && result > 1 && ((unsigned)result >> 1) == ui->session) {
        if (result & 1) {
            ui->extended = 1;
            if (ui->body.text && ui->body.length &&
                ui->dialog(ui->owner, &ui->body, MESSAGE_WITH_CONFIRM_AND_BACK, ui->preview_callback, 1, 0,
                           (void *)(uintptr_t)ui->session) > 0)
                return;
        } else if (ui->dialog(ui->owner, &ui->original, ui->icon, ui->open_warning,
                              ui->options, ui->flags, ui->settings) > 0) {
            return;
        }
    }
    ui->request(PROX_FORMAT_DISCARD, ui->cookie, ui->session);
    ui->session = 0;
    ui->error(ui->owner, PROX_FORMAT_NO_ACCESS, ui->after_error, 0);
}

int prox_format_ui_warning(void *owner, const struct ProxPafWide *message, int icon,
                           ProxFormatCallback result, int options, int flags, void *settings,
                           struct ProxFormatUi *ui)
{
    if (!ui->session || settings != ui->settings || result != ui->finish_warning)
        return ui->error(owner, PROX_FORMAT_NO_ACCESS, ui->after_error, 0);
    int warning = 0;
    struct ProxPafWide extended_message = { ui->warning_text, 0 };
    if (ui->extended) {
        unsigned capacity = sizeof(ui->warning_text) / sizeof(ui->warning_text[0]);
        unsigned suffix = ui->restart_warning.length;
        if (message && message->text && message->length < capacity &&
            suffix && suffix + 1 < capacity - message->length) {
            for (unsigned i = 0; i < message->length; ++i)
                ui->warning_text[extended_message.length++] = message->text[i];
            ui->warning_text[extended_message.length++] = '\n';
            for (unsigned i = 0; i < suffix; ++i)
                ui->warning_text[extended_message.length++] = ui->restart_warning.text[i];
            ui->warning_text[extended_message.length] = 0;
            message = &extended_message;
        } else {
            message = 0;
        }
    }
    if (message)
        warning = ui->dialog(owner, message, icon, ui->warning_callback, options, flags,
                             (void *)(uintptr_t)ui->session);
    if (warning > 0) {
        if (ui->extended)
            ui->saved_warning_back = ui->set_back_guide(0);
        return warning;
    }
    ui->request(PROX_FORMAT_DISCARD, ui->cookie, ui->session);
    ui->session = 0;
    return ui->error(owner, PROX_FORMAT_NO_ACCESS, ui->after_error, 0);
}

void prox_format_ui_preview_result(int choice, void *session, struct ProxFormatUi *ui)
{
    unsigned generation = (unsigned)(uintptr_t)session;
    if (!generation || generation != ui->session)
        return;
    if (choice == ACCEPTED) {
        if (!ui->request(PROX_FORMAT_ADVANCE, ui->cookie, generation)) {
            ui->open_warning(ACCEPTED, ui->settings);
            return;
        }
        ui->error(ui->owner, PROX_FORMAT_UNAVAILABLE, ui->after_error, 0);
    } else {
        ui->request(PROX_FORMAT_DISCARD, ui->cookie, generation);
        ui->open_warning(BACK, ui->settings);
    }
    ui->session = 0;
}

void prox_format_ui_warning_result(int choice, void *session, struct ProxFormatUi *ui)
{
    unsigned generation = (unsigned)(uintptr_t)session;
    if (!generation || generation != ui->session)
        return;
    if (ui->extended)
        ui->set_back_guide(ui->saved_warning_back);
    if (choice == ACCEPTED) {
        if (!ui->request(PROX_FORMAT_APPROVE, ui->cookie, generation)) {
            ui->finish_warning(ACCEPTED, ui->settings);
            return;
        }
        ui->error(ui->owner, PROX_FORMAT_UNAVAILABLE, ui->after_error, 0);
    } else {
        ui->request(PROX_FORMAT_DISCARD, ui->cookie, generation);
        ui->finish_warning(choice, ui->settings);
    }
    ui->session = 0;
}

int prox_format_ui_run(struct ProxFormatUi *ui)
{
    unsigned generation = ui->session;
    if (!generation)
        return PROX_FORMAT_NO_ACCESS;
    ui->session = 0;
    if (!ui->extended) {
        int status = ui->request(PROX_FORMAT_RUN, ui->cookie, generation);
        return status == PROX_FORMAT_NATIVE ? ui->native_worker() : status;
    }

    const uintptr_t *media = ui->media_interface ? *ui->media_interface : 0;
    if (!media || !media[MEDIA_STATE] || !media[MEDIA_GENERATION] || !ui->delay_us) {
        ui->request(PROX_FORMAT_DISCARD, ui->cookie, generation);
        return PROX_FORMAT_MEDIA_NOT_READY;
    }
    unsigned (*media_state)(void) = (void *)media[MEDIA_STATE];
    unsigned (*media_generation)(void) = (void *)media[MEDIA_GENERATION];
    unsigned before_format = media_generation();
    int status = ui->request(PROX_FORMAT_RUN, ui->cookie, generation);
    if (status)
        return status;

    for (unsigned attempt = 0; attempt < MEDIA_WAIT_POLLS; ++attempt) {
        if (ui->delay_us(MEDIA_POLL_US) < 0)
            break;
        if (media_state() == MEDIA_READY && media_generation() != before_format) {
            ui->restart_session = generation;
            return 0;
        }
    }
    return PROX_FORMAT_MEDIA_NOT_READY;
}

int prox_format_ui_complete(void *owner, const struct ProxPafWide *message, int icon,
                            ProxFormatCallback result, int options, int flags, void *data,
                            struct ProxFormatUi *ui)
{
    if (ui->restart_dialog)
        return ui->restart_dialog;
    if (!ui->restart_session)
        return ui->dialog(owner, message, icon, result, options, flags, data);

    ui->owner = owner;
    ui->restart_dismiss = result;
    ui->restart_data = data;
    int dialog = ui->dialog(owner, &ui->restart_notice, MESSAGE_WITH_CONFIRM_ONLY,
                            ui->restart_callback, options, flags, (void *)(uintptr_t)ui->restart_session);
    if (dialog > 0) {
        ui->restart_dialog = dialog;
        ui->saved_restart_confirm = ui->set_confirm_guide(1);
        ui->saved_restart_back = ui->set_back_guide(0);
        return dialog;
    }
    ui->restart_session = 0;
    return ui->dialog(owner, &ui->restart_error, icon, result, options, flags, data);
}

void prox_format_ui_restart_result(int choice, void *session, struct ProxFormatUi *ui)
{
    unsigned generation = (unsigned)(uintptr_t)session;
    if (choice != ACCEPTED || !ui->restart_dialog || !generation || generation != ui->restart_session)
        return;

    ui->restart_dialog = 0;
    ui->restart_session = 0;
    ui->set_confirm_guide(ui->saved_restart_confirm);
    ui->set_back_guide(ui->saved_restart_back);
    ui->request(PROX_FORMAT_RESTART, ui->cookie, generation);
    ui->dialog(ui->owner, &ui->restart_error, 2, ui->restart_dismiss, 4, 0, ui->restart_data);
}

void prox_format_ui_show_guide(struct ProxFormatUi *ui)
{
    ui->show_guide();
    if (ui->restart_dialog) {
        ui->set_confirm_guide(1);
        ui->set_back_guide(0);
    }
}
