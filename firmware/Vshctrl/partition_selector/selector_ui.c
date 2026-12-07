/* GPL-3.0-or-later */
#include <stddef.h>

#include "selector_ui.h"

enum { STOCK = 0, CONTEXT, OPENING, RESUMING, OPEN_SELECTOR = 0x505801 };

_Static_assert(sizeof(struct SelectorRow) == 60, "VSH context row");
_Static_assert(sizeof(struct SelectorPadSample) == 16, "VSH controller sample");
#ifdef __mips__
_Static_assert(offsetof(struct SelectorVshItem, title) == 43, "VSH item title");
#endif

static inline __attribute__((always_inline)) int is_memory_stick(const struct PartitionSelectorUi *ui,
                                                                const struct SelectorVshItem *item)
{
    if (!item)
        return 0;
    for (unsigned i = 0; i < sizeof(ui->memory_stick_title); ++i) {
        if (item->title[i] != ui->memory_stick_title[i])
            return 0;
    }
    return 1;
}

static inline __attribute__((always_inline)) int same_item(const struct PartitionSelectorUi *ui, void *xmb,
                                                           const struct SelectorVshItem *item)
{
    return ui->xmb == xmb && item && ui->item_id == item->id && ui->item_action == item->action &&
           ui->item_argument == item->argument && ui->stock_options == item->options && is_memory_stick(ui, item);
}

static inline __attribute__((always_inline)) int shown(const struct PartitionSelectorUi *ui, void *xmb,
                                                       const struct SelectorVshItem *item)
{
    return ui->mode == CONTEXT && same_item(ui, xmb, item);
}

static inline __attribute__((always_inline)) void synthetic(struct SelectorRow *row, int action, int arg)
{
    row->text[0] = '#';
    row->text[1] = 0;
    row->sound = 0;
    row->action = action;
    row->argument = arg;
}

static inline __attribute__((always_inline)) void finish(struct PartitionSelectorUi *ui, unsigned count)
{
    ui->count = count;
    ui->rows[count].text[0] = 0;
    ui->rows[count].argument = -1;
}

int prox_selector_ui_open(void *xmb, struct PartitionSelectorUi *ui)
{
    ui->mode = STOCK;
    int has_options = ui->has_options(xmb);
    const struct SelectorVshItem *item = has_options ? ui->current_item(xmb) : NULL;
    int recognized = is_memory_stick(ui, item);
    if (!recognized)
        return has_options;
    int availability = ui->request(SELECTOR_AVAILABLE, ui->cookie, 0);
    if (availability <= 1 && availability != SELECTOR_CATALOG_PENDING)
        return has_options;

    int count = ui->stock_count(xmb);
    const struct SelectorRow *stock = ui->stock_rows(xmb);
    if (count < 1 || count > SELECTOR_STOCK_ROWS || !stock || !item->options)
        return has_options;
    synthetic(&ui->rows[0], OPEN_SELECTOR, 0);
    for (int i = 0; i < count; ++i) {
        const struct SelectorRow *row = &stock[i];
        if (!row->text[0] || row->argument == -1)
            return has_options;
        for (unsigned j = 0; j < sizeof(row->text); ++j)
            ui->rows[i + 1].text[j] = row->text[j];
        ui->rows[i + 1].sound = row->sound;
        ui->rows[i + 1].action = row->action;
        ui->rows[i + 1].argument = row->argument;
    }
    finish(ui, count + 1);
    ui->xmb = xmb;
    ui->stock_options = item->options;
    ui->item_id = item->id;
    ui->item_action = item->action;
    ui->item_argument = item->argument;
    ui->mode = CONTEXT;
    *ui->last_context_item = NULL;
    return 1;
}

int prox_selector_ui_count(void *xmb, struct PartitionSelectorUi *ui)
{
    if (ui->mode == CONTEXT && shown(ui, xmb, ui->current_item(xmb)))
        return (int)ui->count;
    return ui->stock_count(xmb);
}

const struct SelectorRow *prox_selector_ui_rows(void *xmb, struct PartitionSelectorUi *ui)
{
    if (ui->mode == CONTEXT && shown(ui, xmb, ui->current_item(xmb)))
        return ui->rows;
    return ui->stock_rows(xmb);
}

const struct SelectorRow *prox_selector_ui_row(void *xmb, const struct SelectorVshItem *item, int index,
                                               struct PartitionSelectorUi *ui)
{
    if (shown(ui, xmb, item))
        return (unsigned)index < ui->count ? &ui->rows[index] : NULL;
    return ui->stock_row(xmb, item, index);
}

const uint16_t *prox_selector_ui_text(void *view, const char *name, struct PartitionSelectorUi *ui)
{
    if (ui->mode == CONTEXT && name == ui->rows[0].text)
        return ui->option_text;
    return ui->stock_text(view, name);
}

int prox_selector_ui_action(int action, int argument, struct PartitionSelectorUi *ui)
{
    if (action == OPEN_SELECTOR) {
        if (ui->mode == CONTEXT && !argument) {
            ui->mode = OPENING;
            ui->close_context();
        }
        return 0;
    }
    ui->mode = STOCK;
    return ui->stock_action(action, argument);
}

void prox_selector_ui_set_count(void *list, int count, struct PartitionSelectorUi *ui)
{
    ui->stock_set_count(list, count);
    if (ui->mode == CONTEXT && count == (int)ui->count)
        ui->set_selection(list, 0);
}

static inline __attribute__((always_inline)) int valid_native_pointer(uintptr_t value)
{
#ifdef __mips__
    return !(value & 3u) && value >= 0x08800000u && value < 0x0c000000u;
#else
    return value != 0;
#endif
}

int prox_selector_ui_pad(struct SelectorPadSample *sample, int count, struct PartitionSelectorUi *ui)
{
    int result = ui->stock_pad(sample, count);
    if (result != 1 || count != 1 || (!ui->dialog && !ui->drain_pad && !ui->pending_frame))
        return result;

    unsigned buttons = sample->buttons & SELECTOR_PAD_KEYS;
    if (ui->dialog) {
        int pass = ui->view == SELECTOR_PROGRESS ? 0 : ui->request(SELECTOR_WINDOW_PAD, ui->cookie, buttons);
        sample->buttons = pass >= 0 ? sample->buttons & (unsigned)pass : 0;
    } else {
        ui->drain_pad = buttons != 0;
        sample->buttons = 0;
    }
    sample->lx = 128;
    sample->ly = 128;
    return result;
}

static inline __attribute__((always_inline)) void restore_guides(struct PartitionSelectorUi *ui)
{
    if (ui->guides_owned) {
        ui->guides_owned = 0;
        ui->guides.set_confirm(ui->saved_confirm);
        ui->guides.set_back(ui->saved_back);
    }
    if (ui->labels_owned) {
        ui->labels_owned = 0;
        struct SelectorPafWide discarded;
        ui->guides.replace_confirm_label(&discarded, ui->saved_confirm_label.text);
        ui->guides.release_label(&discarded);
        ui->guides.replace_back_label(&discarded, ui->saved_back_label.text);
        ui->guides.release_label(&discarded);
        ui->guides.release_label(&ui->saved_confirm_label);
        ui->guides.release_label(&ui->saved_back_label);
    }
}

void prox_selector_ui_dialog_result(int choice, void *context)
{
    (void)choice;
    struct PartitionSelectorUi *ui = context;
    if (ui->dialog) {
        ui->dialog = 0;
        ui->drain_pad = 1;
        restore_guides(ui);
        if (ui->view == SELECTOR_NOTICE) {
            if (ui->request(SELECTOR_DISMISS_NOTICE, ui->cookie, 0) > 0)
                ui->mode = RESUMING;
        } else {
            ui->request(SELECTOR_CLOSE_WINDOW, ui->cookie, 0);
        }
    }
}

void prox_selector_ui_notice(void *xmb, int notice, int argument, struct PartitionSelectorUi *ui)
{
    /* Sony notice 13 asks to format the Memory Stick. During our own remount
       the active dialog already reports progress and recovery. */
    if (notice == 13 && xmb == ui->xmb && ui->dialog &&
        ui->request(SELECTOR_MOUNT_NOTICE, ui->cookie, 0) > 0)
        return;
    ui->stock_notice(xmb, notice, argument);
}

static inline __attribute__((always_inline)) unsigned frame_view(unsigned frame)
{
    return (frame >> SELECTOR_FRAME_VIEW_SHIFT) & 3u;
}

static inline __attribute__((always_inline)) void set_scrollbar(struct PartitionSelectorUi *ui, void *box,
                                                                 unsigned frame)
{
    unsigned count = (frame >> SELECTOR_FRAME_COUNT_SHIFT) & 31u;
    if (count <= SELECTOR_VISIBLE_ROWS || !ui->scrollbar.methods)
        return;
    uintptr_t *bar = (void *)((uintptr_t *)box)[0x90 / 4];
    if (!valid_native_pointer((uintptr_t)bar) || *bar != ui->scrollbar.methods)
        return;
    unsigned first = frame >> SELECTOR_FRAME_FIRST_SHIFT;
    ui->scrollbar.set_total(bar, (float)count);
    ui->scrollbar.set_visible(bar, ui->scrollbar.visible_rows);
    ui->scrollbar.set_position(bar, (float)first);
    /* The stock text overflow path enables both native visibility flags. */
    ((uint8_t *)bar)[509] = 1;
    ((uint8_t *)bar)[510] = 1;
    ui->scrollbar.refresh_visibility(bar);
}

static inline __attribute__((always_inline)) int show_dialog(struct PartitionSelectorUi *ui, unsigned frame)
{
    unsigned length = frame & SELECTOR_FRAME_LENGTH;
    void *resource = (void *)*ui->native.resource;
    if (!length || length >= SELECTOR_BODY_UNITS || !valid_native_pointer((uintptr_t)resource))
        return 0;
    void *owner = ui->native.find_owner(resource, ui->native.owner_name);
    if (!valid_native_pointer((uintptr_t)owner))
        return 0;
    struct SelectorPafWide body = {ui->body_text, length};
    ui->view = frame_view(frame);
    ui->dialog = ui->native.open(owner, &body, 5, ui->native.result, 1, 0, ui);
    if (!valid_native_pointer(ui->dialog)) {
        ui->dialog = 0;
        return 0;
    }
    void *box = *(void **)ui->dialog;
    if (valid_native_pointer((uintptr_t)box))
        set_scrollbar(ui, box, frame);
    if (ui->guides.set_confirm) {
        if (!ui->labels_owned && ui->guides.confirm_label) {
            const uint16_t *confirm_label = ui->guides.confirm_label();
            const uint16_t *back_label = ui->guides.back_label();
            if (confirm_label && back_label) {
                ui->guides.replace_confirm_label(&ui->saved_confirm_label, confirm_label);
                ui->guides.replace_back_label(&ui->saved_back_label, back_label);
                ui->labels_owned = 1;
            }
        }
        int confirm = ui->guides.set_confirm(ui->view == SELECTOR_LIST);
        int back = ui->guides.set_back(ui->view != SELECTOR_PROGRESS);
        if (!ui->guides_owned) {
            ui->saved_confirm = confirm;
            ui->saved_back = back;
            ui->guides_owned = 1;
        }
    }
    if (ui->view == SELECTOR_PROGRESS)
        ui->request(SELECTOR_PROGRESS_SHOWN, ui->cookie, 0);
    return 1;
}

static inline __attribute__((always_inline)) void close_for_replacement(struct PartitionSelectorUi *ui)
{
    uintptr_t dialog = ui->dialog;
    uintptr_t *handle = (void *)dialog;
    /* Only disarm the action callback associated with this selector handle. */
    if (handle[1] == (uintptr_t)ui->native.result)
        handle[1] = 0;
    ui->dialog = 0;
    ui->drain_pad = 1;
    ui->native.close(dialog);
    if (!ui->pending_frame)
        restore_guides(ui);
}

static inline __attribute__((always_inline)) void update_dialog_body(struct PartitionSelectorUi *ui, void *box,
                                                                      const struct SelectorPafWide *body)
{
    if (ui->set_text) {
        const uintptr_t *widget = (const void *)((const uintptr_t *)box)[SELECTOR_PAF_BODY_WIDGET];
        const uintptr_t *methods = valid_native_pointer((uintptr_t)widget) ? (const void *)*widget : NULL;
        if (valid_native_pointer((uintptr_t)methods) && methods[SELECTOR_PAF_SET_TEXT_SLOT] == (uintptr_t)ui->set_text) {
            /* Keep Sony's stored message current for later layout changes without replaying the dialog animation. */
            struct SelectorPafWide *stored = (void *)((uintptr_t *)box + SELECTOR_PAF_BODY_TEXT);
            ui->copy_body(stored, body);
            ui->set_text((void *)widget, stored, SELECTOR_PAF_BODY_PROPERTY);
            return;
        }
    }
    ui->native.set_body(box, body);
}

void prox_selector_ui_frame(struct PartitionSelectorUi *ui)
{
    ui->stock_frame();
    unsigned pending = ui->pending_frame;
    if (pending) {
        ui->pending_frame = 0;
        if (!show_dialog(ui, pending)) {
            restore_guides(ui);
            ui->request(SELECTOR_CLOSE_WINDOW, ui->cookie, 0);
        }
        return;
    }
    if (ui->dialog) {
        int frame = ui->request(SELECTOR_WINDOW_FRAME, ui->cookie, 0);
        if (frame < 0 || (frame > 0 && frame_view((unsigned)frame) != ui->view)) {
            if (frame > 0)
                ui->pending_frame = (unsigned)frame;
            close_for_replacement(ui);
        } else if (frame > 0) {
            unsigned length = (unsigned)frame & SELECTOR_FRAME_LENGTH;
            void *box = *(void **)ui->dialog;
            if (length && length < SELECTOR_BODY_UNITS && valid_native_pointer((uintptr_t)box)) {
                struct SelectorPafWide body = {ui->body_text, length};
                update_dialog_body(ui, box, &body);
                set_scrollbar(ui, box, (unsigned)frame);
            }
        }
        return;
    }
    int resuming = ui->mode == RESUMING;
    if (ui->mode != OPENING && !resuming)
        return;
    void *xmb = ui->xmb;
    if (*(const volatile uint8_t *)((const char *)xmb + SELECTOR_CONTEXT_FLAG))
        return;
    ui->mode = STOCK;
    if (resuming || (same_item(ui, xmb, ui->current_item(xmb)) &&
                     ui->request(SELECTOR_OPEN_WINDOW, ui->cookie, 0) >= 0)) {
        int frame = ui->request(SELECTOR_WINDOW_FRAME, ui->cookie, 0);
        if (frame <= 0 || !show_dialog(ui, (unsigned)frame))
            ui->request(SELECTOR_CLOSE_WINDOW, ui->cookie, 0);
    }
}
