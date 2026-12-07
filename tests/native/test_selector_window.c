/* GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "selector_window.h"

static void inspect(const struct SelectorWindow *window, char *out)
{
    uint16_t text[SELECTOR_BODY_UNITS];
    unsigned length = selector_window_text(text, window);
    assert(length < SELECTOR_BODY_UNITS && text[length] == 0);
    for (unsigned i = 0; i < length; ++i)
        out[i] = (char)text[i];
    out[length] = 0;
}

int main(void)
{
    struct SelectorWindow window = {
        .catalog = {.count = 5, .volumes = {
            {2048, 230686720, 1, "PART 1"},
            {230688768, 230686720, 2, "DOS COPIAS"},
            {461375488, 39319552, 3, "M\xa3sica"},
            {500695040, 100, 4, ""},
            {500695140, 256, 5, "PARTICION 5"},
        }},
        .active = 2, .selected = 1, .state = WINDOW_READY, .spanish = 1,
    };
    char text[SELECTOR_BODY_UNITS];
    struct SelectorWindow loading = {.state = WINDOW_LOADING, .spanish = 1};
    inspect(&loading, text);
    assert(selector_window_view(&loading) == SELECTOR_CARD_STATUS);
    assert(!strcmp(text, "Cambiar partici\xf3n\nLeyendo la tarjeta..."));
    assert(!selector_window_navigate(&loading, SELECTOR_CONFIRM));
    loading.state = WINDOW_SINGLE;
    inspect(&loading, text);
    assert(strstr(text, "una sola partici\xf3n") && !selector_window_navigate(&loading, SELECTOR_CONFIRM));
    inspect(&window, text);
    assert(!strchr(text, '#') && !strchr(text, '/'));
    assert(strstr(text, "\n\xa0 PART 1 (110 GiB)\n\xa6 DOS COPIAS (110 GiB)\n\xa0 M\xfasica (18,74 GiB - Activa)"));
    char moved[SELECTOR_BODY_UNITS];
    window.selected = 0;
    inspect(&window, moved);
    assert(strlen(text) == strlen(moved));
    unsigned changed = 0;
    for (unsigned i = 0; text[i]; ++i) {
        if (text[i] != moved[i]) {
            assert(i && text[i - 1] == '\n');
            assert((unsigned char)text[i] == 0xa0 || (unsigned char)text[i] == 0xa6);
            ++changed;
        }
    }
    assert(changed == 2);
    assert(!strstr(text, "PARTICION 5"));
    window.selected = 4;
    inspect(&window, text);
    assert(strstr(text, "\n\xa6 PARTICION 5 (0 GiB)"));
    assert(!strstr(text, "DOS COPIAS") && selector_window_first(&window) == 2);
    window.selected = 2;
    inspect(&window, text);
    assert(strstr(text, "\n\xa6 M\xfasica (18,74 GiB - Activa)"));
    assert(strstr(text, "PART 1") && strstr(text, "DOS COPIAS") && selector_window_first(&window) == 0);
    window.target = window.catalog.volumes[1];
    window.target_index = 1;
    window.state = WINDOW_CHANGING;
    inspect(&window, text);
    assert(selector_window_view(&window) == SELECTOR_PROGRESS);
    assert(!strcmp(text, "Cambiando a la partici\xf3n DOS COPIAS..."));
    window.state = WINDOW_READING;
    window.detail = 45;
    inspect(&window, text);
    assert(!strcmp(text, "Cambiando a la partici\xf3n DOS COPIAS..."));
    window.state = WINDOW_RECOVERED;
    inspect(&window, text);
    assert(selector_window_view(&window) == SELECTOR_NOTICE);
    assert(strstr(text, "No se pudo cambiar a DOS COPIAS.\nSe restaur\xf3 la partici\xf3n anterior.\nC\xf3" "digo 45"));
    assert(!strstr(text, "GiB") && !selector_window_navigate(&window, SELECTOR_CONFIRM));
    window.state = WINDOW_READY;
    window.selected = 3;
    window.active = 3;
    window.spanish = 0;
    inspect(&window, text);
    assert(strstr(text, "\n\xa6 Partition 4 (0 GiB - Active)"));
    assert(!selector_window_navigate(&window, SELECTOR_CONFIRM));
    assert(selector_window_navigate(&window, SELECTOR_NEXT) && window.selected == 4);
    assert(selector_window_navigate(&window, SELECTOR_CONFIRM));
    assert(selector_window_navigate(&window, SELECTOR_NEXT) && window.selected == 0);
    assert(selector_window_navigate(&window, SELECTOR_PREVIOUS) && window.selected == 4);
    window.state = WINDOW_CHANGING;
    assert(!selector_window_navigate(&window, SELECTOR_CONFIRM));
    assert(!selector_window_navigate(&window, SELECTOR_NEXT) && window.selected == 4);
    window.catalog.count = 10;
    window.state = WINDOW_READY;
    window.selected = 9;
    assert(selector_window_first(&window) == 7);
    assert(selector_window_navigate(&window, SELECTOR_NEXT) && !selector_window_first(&window));
    puts("PASS native body text carries navigation, confirmation, paging, renamed labels, fallback, capacity and mounted status");
}
