/* GPL-3.0-or-later */
#ifndef PROX_RESIDENT_PREINSTALL_H
#define PROX_RESIDENT_PREINSTALL_H

#include <stdint.h>

int prox_resident_capacity_ready(const char *installer_path, const uint32_t *module_sizes,
                                 unsigned int module_count);
int prox_resident_capacity_for_cleanup(const char *installer_path, const uint32_t *module_sizes,
                                       unsigned int module_count);
int prox_resident_cleanup_before_install(const char *target_build);
int prox_resident_restore_flash0(void);

#endif
