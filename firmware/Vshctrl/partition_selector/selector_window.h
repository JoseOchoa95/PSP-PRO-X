/* GPL-3.0-or-later */
#ifndef PROX_PHASE6_SELECTOR_WINDOW_H
#define PROX_PHASE6_SELECTOR_WINDOW_H

#include <stdint.h>
#include "memory_stick_partition_catalog.h"
#include "selector_ui.h"

enum SelectorWindowState {
    WINDOW_CLOSED, WINDOW_LOADING, WINDOW_READY, WINDOW_CHANGING, WINDOW_READING,
    WINDOW_CHANGED, WINDOW_SCAN_FAILED, WINDOW_BLOCKED, WINDOW_RECOVERED, WINDOW_UNAVAILABLE,
    WINDOW_SINGLE,
};

enum SelectorNavigation { SELECTOR_PREVIOUS, SELECTOR_NEXT, SELECTOR_CONFIRM };

struct SelectorWindow {
    struct ProxMemoryStickCatalog catalog;
    unsigned active, selected, detail;
    int spanish, circle_confirm;
    enum SelectorWindowState state;
    struct Fat32VolumeIdentity target;
    unsigned target_index;
};

int selector_window_navigate(struct SelectorWindow *window, enum SelectorNavigation input);
unsigned selector_window_text(uint16_t output[SELECTOR_BODY_UNITS], const struct SelectorWindow *window);
enum SelectorView selector_window_view(const struct SelectorWindow *window);
unsigned selector_window_first(const struct SelectorWindow *window);

#endif
