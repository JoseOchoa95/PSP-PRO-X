/* The native modal borrows the current page. Its callback only dismisses it. */
#include "native_update_power_ui.h"

static inline __attribute__((always_inline)) int user_address(uintptr_t address, unsigned int bytes)
{
#ifdef PROX_UPDATE_POWER_UI_TEST
    (void)bytes;
    return address != 0;
#else
    return address >= 0x08800000u && address <= 0x0c000000u - bytes && !(address & 3u);
#endif
}

int prox_update_power_ui_check(const uint32_t *event, struct ProxUpdatePowerUi *ui)
{
    if (!user_address((uintptr_t)event, 3 * sizeof(*event)))
        return 0;
    if (ui->open)
        return 0;
    /* Preserve the original callback's treatment of non-activation events. */
    if (event[2] & 0x8000u)
        return 1;
    if (ui->power_online() == 1)
        return 1;
    ui->open = 1;
    ui->pending = 1;
    ui->dialog_result = 0;
    if (++ui->generation == 0)
        ++ui->generation;
    ui->saved_confirm = ui->show_confirm(1);
    ui->saved_back = ui->show_back(0);
    /* The stock Memory Stick warning constructs and destroys its own PAF
     * string and opens the modal with its original page and arguments. */
    ui->stock_notice(ui->key, 0, 2, 0);
    if (ui->open && ui->dialog_result <= 0) {
        ui->open = 0;
        ui->pending = 0;
        ui->show_confirm(ui->saved_confirm);
        ui->show_back(ui->saved_back);
    } else if (ui->open) {
        ui->show_confirm(1);
        ui->show_back(0);
    }
    return 0;
}

void prox_update_power_ui_acknowledge(int choice, uint32_t generation, struct ProxUpdatePowerUi *ui)
{
    /* Confirm-only dialogs close through CommonGui. This callback restores
     * the offer controls and issues no navigation or device I/O. */
    if (!ui->open || choice != 0 || generation != ui->generation)
        return;
    ui->open = 0;
    ui->show_confirm(ui->saved_confirm);
    ui->show_back(ui->saved_back);
}
