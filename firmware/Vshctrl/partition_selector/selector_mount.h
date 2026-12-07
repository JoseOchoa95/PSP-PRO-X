/* GPL-3.0-or-later */
#ifndef PROX_PHASE6_SELECTOR_MOUNT_H
#define PROX_PHASE6_SELECTOR_MOUNT_H

#include "fat32_probe.h"

enum SelectorMountResult {
    SELECTOR_MOUNT_OK, SELECTOR_MOUNT_BUSY, SELECTOR_MOUNT_RECOVERED, SELECTOR_MOUNT_UNAVAILABLE,
    SELECTOR_MOUNT_WAIT,
};

enum SelectorVerifiedVolume { SELECTOR_VERIFIED_PREVIOUS = 1, SELECTOR_VERIFIED_TARGET = 2 };
typedef unsigned (*SelectorVerifyDetached)(const struct Fat32VolumeIdentity *previous,
                                          const struct Fat32VolumeIdentity *target);

/* The identities belong to the monitored physical card. Recheck the layout
   after detaching and before opening either volume again. */
enum SelectorMountResult selector_mount_change(const struct Fat32VolumeIdentity *previous,
                                                const struct Fat32VolumeIdentity *target,
                                                const struct Fat32VolumeIdentity *stock,
                                                SelectorVerifyDetached verify_detached,
                                                unsigned *detail);
int selector_mount_backing_active(void);
/* Borrowed read-only descriptor while the alternate backing owns it. */
int selector_mount_raw_media(void);
int selector_mount_release_removed_card(void);

#endif
