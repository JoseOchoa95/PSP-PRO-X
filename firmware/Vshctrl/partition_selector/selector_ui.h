/* GPL-3.0-or-later */
#ifndef PROX_PHASE6_SELECTOR_UI_H
#define PROX_PHASE6_SELECTOR_UI_H

#include <stdint.h>

enum {
    SELECTOR_STOCK_ROWS = 8, SELECTOR_TEXT_UNITS = 48,
    SELECTOR_AVAILABLE = 0, SELECTOR_OPEN_WINDOW, SELECTOR_OBSERVE,
    SELECTOR_WINDOW_FRAME, SELECTOR_CLOSE_WINDOW, SELECTOR_WINDOW_PAD, SELECTOR_MOUNT_NOTICE,
    SELECTOR_DISMISS_NOTICE, SELECTOR_PROGRESS_SHOWN,
    SELECTOR_CATALOG_PENDING = -2,
    SELECTOR_PAD_UP = 0x10, SELECTOR_PAD_DOWN = 0x40,
    SELECTOR_PAD_CIRCLE = 0x2000, SELECTOR_PAD_CROSS = 0x4000,
    SELECTOR_PAD_KEYS = SELECTOR_PAD_UP | SELECTOR_PAD_DOWN | SELECTOR_PAD_CIRCLE | SELECTOR_PAD_CROSS,
    SELECTOR_BODY_UNITS = 320,
    SELECTOR_CONTEXT_FLAG = 0x14f,
    SELECTOR_PAF_BODY_WIDGET = 0x8c / 4, SELECTOR_PAF_BODY_TEXT = 0xd8 / 4,
    SELECTOR_PAF_SET_TEXT_SLOT = 0xb4 / 4, SELECTOR_PAF_BODY_PROPERTY = 201,
    SELECTOR_VISIBLE_ROWS = 3,
    SELECTOR_FRAME_LENGTH = 0x1ff, SELECTOR_FRAME_VIEW_SHIFT = 9,
    SELECTOR_FRAME_COUNT_SHIFT = 11, SELECTOR_FRAME_FIRST_SHIFT = 16,
};

enum SelectorView { SELECTOR_LIST, SELECTOR_PROGRESS, SELECTOR_NOTICE, SELECTOR_CARD_STATUS };

/* Sony 6.61 option row layout, checked in vsh_module's option callbacks. */
struct SelectorRow {
    char text[48];
    int32_t sound, action, argument;
};

struct SelectorVshItem {
    int32_t id, flags, action, argument;
    const struct SelectorRow *options;
    char reserved[23];
    char title[37];
};

/* The captured XMB controller call requests one 16-byte PSP sample. */
struct SelectorPadSample {
    uint32_t timestamp, buttons;
    uint8_t lx, ly, reserved[6];
};

struct SelectorPafWide {
    const uint16_t *text;
    unsigned length;
};

typedef void (*SelectorDialogResult)(int choice, void *context);

struct SelectorNativeDialog {
    void *(*find_owner)(void *resource, const char *name);
    uintptr_t (*open)(void *owner, const struct SelectorPafWide *message, int type,
                      SelectorDialogResult result, int options, int flags, void *context);
    void (*close)(uintptr_t dialog);
    void (*set_body)(void *message_box, const struct SelectorPafWide *message);
    const void *const volatile *resource;
    const char *owner_name;
    SelectorDialogResult result;
};

struct SelectorNativeScrollbar {
    uintptr_t methods;
    int (*set_total)(void *widget, float value);
    int (*set_visible)(void *widget, float value);
    int (*set_position)(void *widget, float value);
    void (*refresh_visibility)(void *widget);
    float visible_rows;
};

struct SelectorNativeGuides {
    int (*set_confirm)(int visible);
    int (*set_back)(int visible);
    const uint16_t *(*confirm_label)(void);
    const uint16_t *(*back_label)(void);
    void (*replace_confirm_label)(struct SelectorPafWide *previous, const uint16_t *label);
    void (*replace_back_label)(struct SelectorPafWide *previous, const uint16_t *label);
    void (*release_label)(struct SelectorPafWide *label);
};

struct PartitionSelectorUi {
    int (*request)(unsigned command, unsigned cookie, unsigned index);
    const struct SelectorVshItem *(*current_item)(void *xmb);
    int (*has_options)(void *xmb);
    void (*close_context)(void);
    void (*stock_frame)(void);
    int (*stock_count)(void *xmb);
    const struct SelectorRow *(*stock_rows)(void *xmb);
    const struct SelectorRow *(*stock_row)(void *xmb, const struct SelectorVshItem *item, int index);
    const uint16_t *(*stock_text)(void *view, const char *name);
    int (*stock_action)(int action, int argument);
    void (*stock_set_count)(void *list, int count);
    void (*set_selection)(void *list, int index);
    const struct SelectorVshItem *volatile *last_context_item;
    char memory_stick_title[12];
    unsigned cookie;
    uint16_t option_text[SELECTOR_TEXT_UNITS];
    void *xmb;
    const struct SelectorRow *stock_options;
    int32_t item_id, item_action, item_argument;
    unsigned mode, count;
    struct SelectorRow rows[SELECTOR_STOCK_ROWS + 2];
    struct SelectorNativeDialog native;
    uintptr_t dialog;
    uint16_t body_text[SELECTOR_BODY_UNITS];
    int (*stock_pad)(struct SelectorPadSample *sample, int count);
    int drain_pad;
    void (*stock_notice)(void *xmb, int notice, int argument);
    void (*copy_body)(struct SelectorPafWide *destination, const struct SelectorPafWide *source);
    void (*set_text)(void *widget, const struct SelectorPafWide *message, unsigned property);
    unsigned view, pending_frame;
    struct SelectorNativeScrollbar scrollbar;
    struct SelectorNativeGuides guides;
    int guides_owned, saved_confirm, saved_back;
    int labels_owned;
    struct SelectorPafWide saved_confirm_label, saved_back_label;
};

int prox_selector_ui_open(void *xmb, struct PartitionSelectorUi *ui);
int prox_selector_ui_count(void *xmb, struct PartitionSelectorUi *ui);
const struct SelectorRow *prox_selector_ui_rows(void *xmb, struct PartitionSelectorUi *ui);
const struct SelectorRow *prox_selector_ui_row(void *xmb, const struct SelectorVshItem *item, int index,
                                               struct PartitionSelectorUi *ui);
const uint16_t *prox_selector_ui_text(void *view, const char *name, struct PartitionSelectorUi *ui);
int prox_selector_ui_action(int action, int argument, struct PartitionSelectorUi *ui);
void prox_selector_ui_set_count(void *list, int count, struct PartitionSelectorUi *ui);
void prox_selector_ui_frame(struct PartitionSelectorUi *ui);
void prox_selector_ui_dialog_result(int choice, void *context);
int prox_selector_ui_pad(struct SelectorPadSample *sample, int count, struct PartitionSelectorUi *ui);
void prox_selector_ui_notice(void *xmb, int notice, int argument, struct PartitionSelectorUi *ui);

#endif
