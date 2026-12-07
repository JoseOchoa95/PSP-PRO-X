/* GPL-3.0-or-later */
#include <string.h>

#include "memory_stick_partition_catalog.h"

enum { MBR_ENTRIES = 4, MBR_OFFSET = 446, ENTRY_BYTES = 16 };

struct PartitionExtent {
    uint32_t start, sectors;
    unsigned type;
};

struct BoundedVolume {
    ReadFatSector read;
    void *device;
    struct PartitionExtent extent;
};

typedef int (*ReadPartitionIdentity)(ReadFatSector read, void *volume, uint32_t start, uint32_t sectors,
                                     struct Fat32VolumeIdentity *identity);

static uint32_t read32(const unsigned char *data)
{
    return data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static int marked(const unsigned char *sector)
{
    return sector[510] == 0x55 && sector[511] == 0xaa;
}

static int read_entry(const unsigned char *entry, uint32_t base, uint32_t limit,
                      struct PartitionExtent *extent)
{
    static const unsigned char empty[ENTRY_BYTES];
    *extent = (struct PartitionExtent){0};
    if (!memcmp(entry, empty, sizeof(empty)))
        return 1;
    uint32_t relative = read32(entry + 8), count = read32(entry + 12);
    if ((entry[0] != 0 && entry[0] != 0x80) || !entry[4] || entry[4] == 0xee ||
        !relative || base >= limit || relative >= limit - base || !count || count > limit - base - relative)
        return 0;
    *extent = (struct PartitionExtent){base + relative, count, entry[4]};
    return 1;
}

static int extended(unsigned type)
{
    return type == 0x05 || type == 0x0f || type == 0x85;
}

static int overlap(struct PartitionExtent a, struct PartitionExtent b)
{
    return a.sectors && b.sectors && a.start < b.start + b.sectors && b.start < a.start + a.sectors;
}

static int read_in_volume(void *context, uint32_t relative, unsigned char *sector)
{
    const struct BoundedVolume *volume = context;
    return relative < volume->extent.sectors && volume->read(volume->device, volume->extent.start + relative, sector);
}

static int add_volume(struct BoundedVolume *volume, struct ProxMemoryStickCatalog *catalog,
                      ReadPartitionIdentity identify)
{
    unsigned type = volume->extent.type;
    if (type != 0x0b && type != 0x0c)
        return 1;
    if (catalog->count == PROX_MS_PARTITION_LIMIT)
        return 0;
    struct Fat32VolumeIdentity identity;
    if (!identify(read_in_volume, volume, volume->extent.start, volume->extent.sectors, &identity))
        return 0;
    catalog->volumes[catalog->count++] = identity;
    return 1;
}

static int read_logical(ReadFatSector read, void *device, struct PartitionExtent container,
                        struct ProxMemoryStickCatalog *catalog, ReadPartitionIdentity identify)
{
    unsigned char sector[SECTOR_BYTES] __attribute__((aligned(64)));
    uint32_t ebr = container.start;
    uint32_t end = container.start + container.sectors;
    for (unsigned i = 0; i < PROX_MS_PARTITION_LIMIT; ++i) {
        struct PartitionExtent current, next, trailing;
        if (!read(device, ebr, sector) || !marked(sector) ||
            !read_entry(sector + MBR_OFFSET, ebr, end, &current) || !current.sectors || extended(current.type) ||
            !read_entry(sector + MBR_OFFSET + ENTRY_BYTES, container.start, end, &next) ||
            !read_entry(sector + MBR_OFFSET + 2 * ENTRY_BYTES, ebr, end, &trailing) || trailing.type ||
            !read_entry(sector + MBR_OFFSET + 3 * ENTRY_BYTES, ebr, end, &trailing) || trailing.type)
            return 0;
        if (next.sectors && (!extended(next.type) || next.start < current.start + current.sectors))
            return 0;
        struct BoundedVolume volume = {read, device, current};
        if (!add_volume(&volume, catalog, identify))
            return 0;
        if (!next.sectors)
            return 1;
        ebr = next.start;
    }
    return 0;
}

static int read_primary(const unsigned char *sector, uint32_t card_sectors, struct PartitionExtent *primary,
                        struct PartitionExtent *container)
{
    *container = (struct PartitionExtent){0};
    if (!card_sectors || !marked(sector))
        return 0;
    for (unsigned i = 0; i < MBR_ENTRIES; ++i) {
        if (!read_entry(sector + MBR_OFFSET + i * ENTRY_BYTES, 0, card_sectors, &primary[i]))
            return 0;
        for (unsigned j = 0; j < i; ++j) {
            if (overlap(primary[i], primary[j]))
                return 0;
        }
        if (extended(primary[i].type)) {
            if (container->sectors)
                return 0;
            *container = primary[i];
        }
    }
    return 1;
}

int prox_ms_mbr_span(const unsigned char *mbr, uint32_t maximum, uint32_t *end)
{
    struct PartitionExtent primary[MBR_ENTRIES], container;
    if (!read_primary(mbr, maximum, primary, &container))
        return 0;
    uint32_t highest = 0;
    for (unsigned i = 0; i < MBR_ENTRIES; ++i) {
        uint32_t limit = primary[i].start + primary[i].sectors;
        if (limit > highest)
            highest = limit;
    }
    *end = highest;
    return highest != 0;
}

static int read_catalog(ReadFatSector read, void *device, uint32_t card_sectors,
                        struct ProxMemoryStickCatalog *catalog, ReadPartitionIdentity identify)
{
    *catalog = (struct ProxMemoryStickCatalog){0};
    unsigned char sector[SECTOR_BYTES] __attribute__((aligned(64)));
    struct PartitionExtent primary[MBR_ENTRIES], container;
    if (!read(device, 0, sector) || !read_primary(sector, card_sectors, primary, &container))
        return 0;
    struct ProxMemoryStickCatalog found = {0};
    for (unsigned i = 0; i < MBR_ENTRIES; ++i) {
        struct BoundedVolume volume = {read, device, primary[i]};
        if (!add_volume(&volume, &found, identify))
            return 0;
    }
    if (container.sectors && !read_logical(read, device, container, &found, identify))
        return 0;
    *catalog = found;
    return 1;
}

int prox_ms_read_catalog(ReadFatSector read, void *device, uint32_t card_sectors,
                         struct ProxMemoryStickCatalog *catalog)
{
    return read_catalog(read, device, card_sectors, catalog, fat32_read_partition_identity_oem);
}

int prox_ms_read_boot_catalog(ReadFatSector read, void *device, uint32_t card_sectors,
                              struct ProxMemoryStickCatalog *catalog)
{
    return read_catalog(read, device, card_sectors, catalog, fat32_read_partition_boot_identity);
}

int prox_ms_same_volume(const struct Fat32VolumeIdentity *a, const struct Fat32VolumeIdentity *b)
{
    return a->start == b->start && a->sectors == b->sectors && a->serial == b->serial;
}

int prox_ms_find_volume(const struct ProxMemoryStickCatalog *catalog, const struct Fat32VolumeIdentity *volume)
{
    for (unsigned i = 0; i < catalog->count; ++i) {
        if (prox_ms_same_volume(&catalog->volumes[i], volume))
            return (int)i;
    }
    return -1;
}
