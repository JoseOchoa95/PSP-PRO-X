/* GPL-3.0-or-later */
#include "selector_ui.h"
#include "selector_window.h"

struct WindowText {
    uint16_t *output;
    unsigned length;
};

static void put(struct WindowText *text, uint16_t character)
{
    if (text->length < SELECTOR_BODY_UNITS - 1)
        text->output[text->length++] = character;
}

static void append(struct WindowText *text, const char *ascii)
{
    while (*ascii)
        put(text, (unsigned char)*ascii++);
}

static void append_wide(struct WindowText *text, const uint16_t *characters)
{
    while (*characters)
        put(text, *characters++);
}

static void number(struct WindowText *text, unsigned value)
{
    char digits[11];
    unsigned count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (count)
        put(text, (unsigned char)digits[--count]);
}

static const uint16_t codepage_437[128] = {
    0x00c7,0x00fc,0x00e9,0x00e2,0x00e4,0x00e0,0x00e5,0x00e7,0x00ea,0x00eb,0x00e8,0x00ef,0x00ee,0x00ec,0x00c4,0x00c5,
    0x00c9,0x00e6,0x00c6,0x00f4,0x00f6,0x00f2,0x00fb,0x00f9,0x00ff,0x00d6,0x00dc,0x00a2,0x00a3,0x00a5,0x20a7,0x0192,
    0x00e1,0x00ed,0x00f3,0x00fa,0x00f1,0x00d1,0x00aa,0x00ba,0x00bf,0x2310,0x00ac,0x00bd,0x00bc,0x00a1,0x00ab,0x00bb,
    0x2591,0x2592,0x2593,0x2502,0x2524,0x2561,0x2562,0x2556,0x2555,0x2563,0x2551,0x2557,0x255d,0x255c,0x255b,0x2510,
    0x2514,0x2534,0x252c,0x251c,0x2500,0x253c,0x255e,0x255f,0x255a,0x2554,0x2569,0x2566,0x2560,0x2550,0x256c,0x2567,
    0x2568,0x2564,0x2565,0x2559,0x2558,0x2552,0x2553,0x256b,0x256a,0x2518,0x250c,0x2588,0x2584,0x258c,0x2590,0x2580,
    0x03b1,0x00df,0x0393,0x03c0,0x03a3,0x03c3,0x00b5,0x03c4,0x03a6,0x0398,0x03a9,0x03b4,0x221e,0x03c6,0x03b5,0x2229,
    0x2261,0x00b1,0x2265,0x2264,0x2320,0x2321,0x00f7,0x2248,0x00b0,0x2219,0x00b7,0x221a,0x207f,0x00b2,0x25a0,0x00a0,
};

static void capacity(struct WindowText *text, uint32_t sectors, int spanish)
{
    unsigned whole = sectors / 2097152u;
    unsigned fraction = ((sectors % 2097152u) * 100u) / 2097152u;
    number(text, whole);
    if (fraction) {
        put(text, spanish ? ',' : '.');
        if (fraction < 10)
            put(text, '0');
        number(text, fraction);
    }
    append(text, " GiB");
}

static void name(struct WindowText *text, const struct Fat32VolumeIdentity *volume, unsigned index, int spanish)
{
    if (!volume->label[0]) {
        if (spanish) {
            append(text, "Partici");
            put(text, 0x00f3);
            append(text, "n ");
        } else {
            append(text, "Partition ");
        }
        number(text, index + 1);
        return;
    }
    for (unsigned i = 0; i < sizeof(volume->label) && volume->label[i]; ++i) {
        unsigned byte = (unsigned char)volume->label[i];
        put(text, byte >= 128 ? codepage_437[byte - 128] : byte < 32 || byte == 127 ? '?' : byte);
    }
}

enum SelectorView selector_window_view(const struct SelectorWindow *window)
{
    switch (window->state) {
        case WINDOW_LOADING:
        case WINDOW_SINGLE:
            return SELECTOR_CARD_STATUS;
        case WINDOW_CHANGING:
        case WINDOW_READING:
            return SELECTOR_PROGRESS;
        case WINDOW_BLOCKED:
        case WINDOW_RECOVERED:
        case WINDOW_UNAVAILABLE:
        case WINDOW_SCAN_FAILED:
            return SELECTOR_NOTICE;
        default:
            return SELECTOR_LIST;
    }
}

int selector_window_navigate(struct SelectorWindow *window, enum SelectorNavigation input)
{
    switch (window->state) {
        case WINDOW_READY:
        case WINDOW_CHANGED:
            break;
        default:
            return 0;
    }
    if (!window->catalog.count || window->selected >= window->catalog.count)
        return 0;
    switch (input) {
        case SELECTOR_PREVIOUS:
            window->selected = window->selected ? window->selected - 1 : window->catalog.count - 1;
            return 1;
        case SELECTOR_NEXT:
            window->selected = (window->selected + 1) % window->catalog.count;
            return 1;
        case SELECTOR_CONFIRM:
            return window->selected != window->active;
    }
    return 0;
}

unsigned selector_window_first(const struct SelectorWindow *window)
{
    if (window->catalog.count <= SELECTOR_VISIBLE_ROWS)
        return 0;
    unsigned page = window->selected / SELECTOR_VISIBLE_ROWS * SELECTOR_VISIBLE_ROWS;
    unsigned last = window->catalog.count - SELECTOR_VISIBLE_ROWS;
    return page < last ? page : last;
}

static void error_text(struct WindowText *text, const struct SelectorWindow *window)
{
    int es = window->spanish;
    if (window->target.sectors) {
        append(text, es ? "No se pudo cambiar a " : "Could not switch to ");
        name(text, &window->target, window->target_index, es);
        append(text, ".\n");
    }
    switch (window->state) {
        case WINDOW_RECOVERED:
            append_wide(text, es ? u"Se restauró la partición anterior." : u"Previous partition restored.");
            break;
        case WINDOW_BLOCKED:
            append_wide(text, es ? u"Se conserva la partición activa." : u"Previous partition is still active.");
            break;
        case WINDOW_SCAN_FAILED:
            append(text, es ? "No se pudo leer la tarjeta." : "Could not read the card.");
            break;
        default:
            append(text, es ? "No se pudo verificar el montaje." : "Could not verify the mount.");
            break;
    }
    if (window->detail) {
        append_wide(text, es ? u"\nCódigo " : u"\nError code ");
        number(text, window->detail);
    }
}

static void title(struct WindowText *text, const struct SelectorWindow *window)
{
    append_wide(text, window->spanish ? u"Cambiar partición" : u"Switch Partition");
}

static void card_status_text(struct WindowText *text, const struct SelectorWindow *window)
{
    title(text, window);
    put(text, '\n');
    if (window->state == WINDOW_LOADING)
        append(text, window->spanish ? "Leyendo la tarjeta..." : "Reading the card...");
    else
        append_wide(text, window->spanish ? u"La tarjeta tiene una sola partición" : u"The card has one partition");
}

static void list_text(struct WindowText *text, const struct SelectorWindow *window)
{
    title(text, window);
    unsigned first = selector_window_first(window);
    for (unsigned index = first; index < window->catalog.count && index - first < SELECTOR_VISIBLE_ROWS; ++index) {
        put(text, '\n');
        const struct Fat32VolumeIdentity *volume = &window->catalog.volumes[index];
        /* Sony's Latin fonts give the stroke and NBSP the same advance. */
        put(text, index == window->selected ? 0x00a6 : 0x00a0);
        put(text, ' ');
        name(text, volume, index, window->spanish);
        append(text, " (");
        capacity(text, volume->sectors, window->spanish);
        if (index == window->active)
            append(text, window->spanish ? " - Activa" : " - Active");
        put(text, ')');
    }
}

unsigned selector_window_text(uint16_t output[SELECTOR_BODY_UNITS], const struct SelectorWindow *window)
{
    struct WindowText text = {output, 0};
    switch (selector_window_view(window)) {
        case SELECTOR_CARD_STATUS:
            card_status_text(&text, window);
            break;
        case SELECTOR_PROGRESS:
            append_wide(&text, window->spanish ? u"Cambiando a la partición " : u"Switching to ");
            name(&text, &window->target, window->target_index, window->spanish);
            append(&text, "...");
            break;
        case SELECTOR_NOTICE:
            error_text(&text, window);
            break;
        default:
            list_text(&text, window);
            break;
    }
    output[text.length] = 0;
    return text.length;
}
