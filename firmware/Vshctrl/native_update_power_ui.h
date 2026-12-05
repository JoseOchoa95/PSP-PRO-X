/* GPL-3.0-or-later */
#ifndef PROX_NATIVE_UPDATE_POWER_UI_H
#define PROX_NATIVE_UPDATE_POWER_UI_H

#include <stdint.h>

struct ProxUpdatePowerUi {
    int (*power_online)(void);
    void (*stock_notice)(const char *, int, int, int);
    int (*show_confirm)(int);
    int (*show_back)(int);
    const char *key;
    int open;
    int pending;
    int saved_confirm;
    int saved_back;
    int dialog_result;
    uint32_t generation;
};

int prox_update_power_ui_check(const uint32_t *event, struct ProxUpdatePowerUi *ui);
void prox_update_power_ui_acknowledge(int choice, uint32_t generation, struct ProxUpdatePowerUi *ui);

#endif
