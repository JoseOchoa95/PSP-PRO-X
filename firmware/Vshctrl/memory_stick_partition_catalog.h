/* GPL-3.0-or-later */
#ifndef PROX_MEMORY_STICK_PARTITION_CATALOG_H
#define PROX_MEMORY_STICK_PARTITION_CATALOG_H

#include "fat32_probe.h"

enum { PROX_MS_PARTITION_LIMIT = 16 };

struct ProxMemoryStickCatalog {
    struct Fat32VolumeIdentity volumes[PROX_MS_PARTITION_LIMIT];
    unsigned count;
};

/* Returns the declared MBR span. It still needs to be checked against the card. */
int prox_ms_mbr_span(const unsigned char *mbr, uint32_t maximum, uint32_t *end);
/* The reader accepts absolute LBAs within the independently validated card extent. */
int prox_ms_read_catalog(ReadFatSector read, void *device, uint32_t card_sectors,
                         struct ProxMemoryStickCatalog *catalog);
/* Revalidate volume geometry and serials without opening any root directory. */
int prox_ms_read_boot_catalog(ReadFatSector read, void *device, uint32_t card_sectors,
                              struct ProxMemoryStickCatalog *catalog);
int prox_ms_same_volume(const struct Fat32VolumeIdentity *a, const struct Fat32VolumeIdentity *b);
int prox_ms_find_volume(const struct ProxMemoryStickCatalog *catalog, const struct Fat32VolumeIdentity *volume);

#endif
