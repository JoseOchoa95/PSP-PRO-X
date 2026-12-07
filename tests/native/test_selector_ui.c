/* GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "selector_ui.h"

static const struct SelectorRow native[] = {
    {"msgshare_information", 1, 7, 0},
    {{0}, 0, 0, -1},
};
static const struct SelectorVshItem memory_stick = {.id = 30, .options = native, .title = "msgshare_ms"};
static const struct SelectorVshItem replacement = {.id = 30, .options = native, .title = "msgshare_ms"};
static const struct SelectorVshItem other = {.options = native, .title = "other"};
static const uint16_t information[] = {'I', 'n', 'f', 'o', 0};
static const struct SelectorVshItem *focused;
static struct PartitionSelectorUi ui;
static const struct SelectorVshItem *last_context;
static unsigned char context[SELECTOR_CONTEXT_FLAG + 1];
static int list, windows, frames, opens, closes, highlighted = -1, native_action;
static int dialog_opens, updates, notices, releases, show_fails, deliver_body, handle_closed, pad_requests;
static unsigned stock_buttons;
static int available = 3, remounting, native_notice;
static const void *resource = &list;
static uintptr_t box[SELECTOR_PAF_BODY_TEXT + 2], handle[2];
static uintptr_t widget, methods[SELECTOR_PAF_SET_TEXT_SLOT + 1], bar[128];
static SelectorDialogResult dismiss;
static void *dialog_context;
static unsigned next_frame, copies, text_updates, scroll_updates, last_scroll, progress_shown;
static int confirm_guide, back_guide;
static const uint16_t accept_label[] = u"Aceptar", back_label[] = u"Atrás";
static const uint16_t previous_confirm[] = u"Abrir", previous_back[] = u"Cerrar";
static const uint16_t *confirm_text = previous_confirm, *back_text = previous_back;
static unsigned released_labels;

static int request(unsigned command, unsigned cookie, unsigned index)
{
    assert(cookie == 61);
    if (command == SELECTOR_WINDOW_PAD) {
        assert((index & ~SELECTOR_PAD_KEYS) == 0);
        ++pad_requests;
        return SELECTOR_PAD_CIRCLE;
    }
    assert(index == 0);
    if (command == SELECTOR_AVAILABLE)
        return available;
    if (command == SELECTOR_MOUNT_NOTICE)
        return remounting;
    if (command == SELECTOR_PROGRESS_SHOWN) {
        assert(ui.dialog && ui.view == SELECTOR_PROGRESS);
        ++progress_shown;
        return 0;
    }
    if (command == SELECTOR_DISMISS_NOTICE) {
        deliver_body = 1;
        next_frame = SELECTOR_LIST << SELECTOR_FRAME_VIEW_SHIFT;
        return 1;
    }
    if (command == SELECTOR_OPEN_WINDOW) {
        assert(!context[SELECTOR_CONTEXT_FLAG]);
        ++windows;
        deliver_body = 1;
        return 0;
    }
    if (command == SELECTOR_CLOSE_WINDOW) {
        ++releases;
        return 0;
    }
    assert(command == SELECTOR_WINDOW_FRAME);
    if (!deliver_body)
        return 0;
    deliver_body = 0;
    ui.body_text[0] = ++notices == 1 ? 'L' : 'R';
    ui.body_text[1] = 0;
    return 1 | (int)next_frame;
}

static int stock_pad(struct SelectorPadSample *sample, int count)
{
    assert(count == 1);
    *sample = (struct SelectorPadSample){.buttons = stock_buttons, .lx = 160, .ly = 100};
    return 1;
}

static void stock_notice(void *xmb, int notice, int argument)
{
    assert(xmb == context && (notice == 13 || notice == 14) && argument == 0);
    ++native_notice;
}

static void *find_owner(void *arg, const char *name)
{
    assert(arg == &list && !strcmp(name, "AI"));
    return &list;
}

static uintptr_t show(void *owner, const struct SelectorPafWide *body, int type,
                      SelectorDialogResult callback, int options, int flags, void *user)
{
    assert(owner == &list && type == 5 && options == 1 && !flags && user == &ui);
    assert(body->length == 1 && body->text[0] && !body->text[1]);
    ++dialog_opens;
    dismiss = callback;
    dialog_context = user;
    handle[0] = (uintptr_t)box;
    handle[1] = (uintptr_t)callback;
    return show_fails ? 0 : (uintptr_t)handle;
}

static void close_dialog(uintptr_t address)
{
    assert(address == (uintptr_t)handle && !handle[1]);
    ++handle_closed;
}

static void set_body(void *dialog_box, const struct SelectorPafWide *body)
{
    assert(dialog_box == box && body->length == 1 && body->text[0] == 'R');
    ++updates;
}

static void copy_body(struct SelectorPafWide *stored, const struct SelectorPafWide *body)
{
    assert((void *)stored == (void *)(box + SELECTOR_PAF_BODY_TEXT) && body->length == 1);
    *stored = *body;
    ++copies;
}

static void set_text(void *target, const struct SelectorPafWide *body, unsigned property)
{
    assert(target == &widget && body->text[0] == 'R' && property == SELECTOR_PAF_BODY_PROPERTY);
    ++text_updates;
}

static int set_total(void *target, float count)
{
    assert(target == bar && count == 10);
    return 0;
}

static int set_visible(void *target, float count)
{
    assert(target == bar && count == SELECTOR_VISIBLE_ROWS);
    return 0;
}

static int set_position(void *target, float first)
{
    assert(target == bar && first >= 0 && first <= 7);
    last_scroll = (unsigned)first;
    return 0;
}

static void refresh_scroll(void *target)
{
    assert(target == bar && ((uint8_t *)bar)[509] && ((uint8_t *)bar)[510]);
    ++scroll_updates;
}

static int set_confirm_guide(int visible)
{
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

static const uint16_t *native_accept_label(void)
{
    return accept_label;
}

static const uint16_t *native_back_label(void)
{
    return back_label;
}

static void replace_confirm_label(struct SelectorPafWide *previous, const uint16_t *label)
{
    assert(label == accept_label || label == previous_confirm);
    *previous = (struct SelectorPafWide){confirm_text, 1};
    confirm_text = label;
}

static void replace_back_label(struct SelectorPafWide *previous, const uint16_t *label)
{
    assert(label == back_label || label == previous_back);
    *previous = (struct SelectorPafWide){back_text, 1};
    back_text = label;
}

static void release_label(struct SelectorPafWide *label)
{
    assert(label->length == 1 && label->text);
    *label = (struct SelectorPafWide){0};
    ++released_labels;
}

static const struct SelectorVshItem *current_item(void *xmb)
{
    assert(xmb == context);
    return focused;
}

static int has_options(void *xmb)
{
    return current_item(xmb) != NULL;
}

static int open_context(void)
{
    assert(!context[SELECTOR_CONTEXT_FLAG]);
    ++opens;
    int result = prox_selector_ui_open(context, &ui);
    if (result)
        context[SELECTOR_CONTEXT_FLAG] = 1;
    return result;
}

static void close_context(void)
{
    assert(context[SELECTOR_CONTEXT_FLAG]);
    ++closes;
}

static void stock_frame(void)
{
    ++frames;
}

static int stock_count(void *xmb)
{
    return has_options(xmb);
}

static const struct SelectorRow *stock_rows(void *xmb)
{
    return current_item(xmb)->options;
}

static const struct SelectorRow *stock_row(void *xmb, const struct SelectorVshItem *item, int index)
{
    assert(item == current_item(xmb));
    return index == 0 ? &native[0] : NULL;
}

static const uint16_t *stock_text(void *view, const char *name)
{
    assert(view == context && !strcmp(name, native[0].text));
    return information;
}

static int stock_action(int action, int argument)
{
    assert(action == 7 && argument == 0);
    return ++native_action;
}

static void set_count(void *element, int count)
{
    assert(element == &list && (count == 2 || count == 3));
}

static void set_selection(void *element, int index)
{
    assert(element == &list);
    highlighted = index;
}

int main(void)
{
    ui = (struct PartitionSelectorUi){
        .request = request, .current_item = current_item, .has_options = has_options,
        .close_context = close_context, .stock_frame = stock_frame,
        .stock_count = stock_count, .stock_rows = stock_rows,
        .stock_row = stock_row, .stock_text = stock_text, .stock_action = stock_action,
        .stock_set_count = set_count, .set_selection = set_selection,
        .memory_stick_title = "msgshare_ms", .cookie = 61, .last_context_item = &last_context,
        .stock_pad = stock_pad, .stock_notice = stock_notice,
        .option_text = {'S', 0},
        .native = {find_owner, show, close_dialog, set_body, &resource, "AI", prox_selector_ui_dialog_result},
        .guides = {set_confirm_guide, set_back_guide, native_accept_label, native_back_label,
                   replace_confirm_label, replace_back_label, release_label},
    };
    struct SelectorPadSample sample;
    stock_buttons = SELECTOR_PAD_UP | SELECTOR_PAD_CROSS;
    assert(prox_selector_ui_pad(&sample, 1, &ui) == 1 && !pad_requests);
    assert(sample.buttons == stock_buttons && sample.lx == 160 && sample.ly == 100);
    focused = &other;
    assert(open_context() == 1 && windows == 0 && prox_selector_ui_rows(context, &ui) == native);
    context[SELECTOR_CONTEXT_FLAG] = 0;
    focused = &memory_stick;
    available = 1;
    assert(open_context() == 1 && windows == 0 && prox_selector_ui_count(context, &ui) == 1);
    context[SELECTOR_CONTEXT_FLAG] = 0;
    available = SELECTOR_CATALOG_PENDING;
    last_context = focused;
    assert(open_context() == 1 && windows == 0 && prox_selector_ui_count(context, &ui) == 2 && !last_context);
    const struct SelectorRow *rows = prox_selector_ui_rows(context, &ui);
    assert(prox_selector_ui_text(context, rows[0].text, &ui) == ui.option_text);
    assert(prox_selector_ui_text(context, rows[1].text, &ui) == information);
    prox_selector_ui_set_count(&list, 2, &ui);
    assert(highlighted == 0);
    assert(prox_selector_ui_action(rows[1].action, rows[1].argument, &ui) == 1 && native_action == 1);
    context[SELECTOR_CONTEXT_FLAG] = 0;
    assert(open_context() == 1 && windows == 0);
    focused = &replacement;
    assert(prox_selector_ui_row(context, focused, 0, &ui) == &rows[0]);
    assert(prox_selector_ui_action(rows[0].action, rows[0].argument, &ui) == 0 && !windows && closes == 1);
    prox_selector_ui_frame(&ui);
    assert(!windows && opens == 4 && frames == 1);
    context[SELECTOR_CONTEXT_FLAG] = 0;
    prox_selector_ui_frame(&ui);
    assert(windows == 1 && opens == 4 && prox_selector_ui_count(context, &ui) == 1);
    prox_selector_ui_frame(&ui);
    assert(windows == 1 && dialog_opens == 1 && !updates);
    assert(confirm_guide && back_guide);
    assert(confirm_text == accept_label && back_text == back_label);
    prox_selector_ui_notice(context, 13, 0, &ui);
    assert(native_notice == 1);
    remounting = 1;
    prox_selector_ui_notice(context, 13, 0, &ui);
    assert(native_notice == 1);
    prox_selector_ui_notice(context, 14, 0, &ui);
    assert(native_notice == 2);
    remounting = 0;
    available = 3;
    deliver_body = 1;
    prox_selector_ui_frame(&ui);
    assert(updates == 1 && dialog_opens == 1);
    assert(prox_selector_ui_pad(&sample, 1, &ui) == 1 && pad_requests == 1);
    assert(!sample.buttons && sample.lx == 128 && sample.ly == 128);
    stock_buttons = SELECTOR_PAD_CIRCLE | SELECTOR_PAD_DOWN;
    assert(prox_selector_ui_pad(&sample, 1, &ui) == 1 && pad_requests == 2);
    assert(sample.buttons == SELECTOR_PAD_CIRCLE);
    dismiss(-1, dialog_context);
    assert(releases == 1 && !ui.dialog && !handle_closed);
    assert(!confirm_guide && !back_guide);
    assert(confirm_text == previous_confirm && back_text == previous_back && released_labels == 4);
    assert(prox_selector_ui_pad(&sample, 1, &ui) == 1 && !sample.buttons && pad_requests == 2);
    stock_buttons = 0;
    assert(prox_selector_ui_pad(&sample, 1, &ui) == 1 && !sample.buttons && !ui.drain_pad);
    stock_buttons = SELECTOR_PAD_UP;
    assert(prox_selector_ui_pad(&sample, 1, &ui) == 1 && sample.buttons == stock_buttons);

    assert(open_context() == 1);
    assert(prox_selector_ui_action(rows[0].action, rows[0].argument, &ui) == 0 && windows == 1);
    context[SELECTOR_CONTEXT_FLAG] = 0;
    focused = &other;
    prox_selector_ui_frame(&ui);
    assert(windows == 1 && opens == 5);
    focused = &memory_stick;
    assert(open_context() == 1);
    assert(prox_selector_ui_action(rows[0].action, rows[0].argument, &ui) == 0);
    context[SELECTOR_CONTEXT_FLAG] = 0;
    show_fails = 1;
    prox_selector_ui_frame(&ui);
    assert(windows == 2 && dialog_opens == 2 && releases == 2 && !ui.dialog && !handle_closed);

    show_fails = 0;
    ui.copy_body = copy_body;
    ui.set_text = set_text;
    ui.scrollbar = (struct SelectorNativeScrollbar){61, set_total, set_visible, set_position, refresh_scroll,
                                                   SELECTOR_VISIBLE_ROWS};
    box[SELECTOR_PAF_BODY_WIDGET] = (uintptr_t)&widget;
    box[0x90 / 4] = (uintptr_t)bar;
    bar[0] = 61;
    widget = (uintptr_t)methods;
    methods[SELECTOR_PAF_SET_TEXT_SLOT] = (uintptr_t)set_text;
    assert(open_context() == 1);
    prox_selector_ui_action(rows[0].action, 0, &ui);
    context[SELECTOR_CONTEXT_FLAG] = 0;
    next_frame = 10 << SELECTOR_FRAME_COUNT_SHIFT;
    prox_selector_ui_frame(&ui);
    assert(windows == 3 && dialog_opens == 3 && scroll_updates == 1 && !last_scroll);
    next_frame |= 7 << SELECTOR_FRAME_FIRST_SHIFT;
    deliver_body = 1;
    prox_selector_ui_frame(&ui);
    assert(dialog_opens == 3 && updates == 1 && copies == 1 && text_updates == 1);
    assert(scroll_updates == 2 && last_scroll == 7);
    next_frame = SELECTOR_PROGRESS << SELECTOR_FRAME_VIEW_SHIFT;
    deliver_body = 1;
    prox_selector_ui_frame(&ui);
    assert(!ui.dialog && ui.pending_frame && handle_closed == 1 && !progress_shown);
    prox_selector_ui_frame(&ui);
    assert(ui.dialog && ui.view == SELECTOR_PROGRESS && dialog_opens == 4 && progress_shown == 1);
    assert(!confirm_guide && !back_guide);
    unsigned previous_pad_requests = (unsigned)pad_requests;
    assert(prox_selector_ui_pad(&sample, 1, &ui) == 1 && !sample.buttons && (unsigned)pad_requests == previous_pad_requests);
    next_frame = SELECTOR_NOTICE << SELECTOR_FRAME_VIEW_SHIFT;
    deliver_body = 1;
    prox_selector_ui_frame(&ui);
    prox_selector_ui_frame(&ui);
    assert(ui.dialog && ui.view == SELECTOR_NOTICE && dialog_opens == 5 && handle_closed == 2);
    assert(!confirm_guide && back_guide);
    assert(back_text == back_label && released_labels == 4);
    dismiss(-1, dialog_context);
    prox_selector_ui_frame(&ui);
    assert(ui.dialog && ui.view == SELECTOR_LIST && dialog_opens == 6 && releases == 2);
    assert(confirm_guide && back_guide);
    dismiss(-1, dialog_context);
    assert(open_context() == 1);
    prox_selector_ui_action(rows[0].action, 0, &ui);
    context[SELECTOR_CONTEXT_FLAG] = 0;
    next_frame = SELECTOR_CARD_STATUS << SELECTOR_FRAME_VIEW_SHIFT;
    prox_selector_ui_frame(&ui);
    assert(ui.dialog && ui.view == SELECTOR_CARD_STATUS && dialog_opens == 7);
    assert(!confirm_guide && back_guide);
    assert(back_text == back_label);
    next_frame = SELECTOR_LIST << SELECTOR_FRAME_VIEW_SHIFT;
    deliver_body = 1;
    prox_selector_ui_frame(&ui);
    assert(!ui.dialog && ui.pending_frame);
    prox_selector_ui_frame(&ui);
    assert(ui.dialog && ui.view == SELECTOR_LIST && dialog_opens == 8 && text_updates == 1);
    assert(confirm_guide && back_guide);
    puts("PASS native picker updates in place, scrolls, and returns from a separate notice dialog");
}
