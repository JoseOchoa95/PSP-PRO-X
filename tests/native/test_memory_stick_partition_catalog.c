/* GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "memory_stick_partition_catalog.h"

enum { VOLUME_SECTORS = 70000, FIRST = 2048, EXTENDED = 90000, LOGICAL = 92048, CARD = 175000 };

struct Card {
    unsigned char table[512], ebr[512], first_boot[512], first_root[512], logical_boot[512], logical_root[512];
};

static void put32(unsigned char *data, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        data[i] = value >> (8 * i);
}

static void entry(unsigned char *table, unsigned index, unsigned type, uint32_t start, uint32_t sectors)
{
    unsigned char *slot = table + 446 + index * 16;
    memset(slot, 0, 16);
    slot[4] = type;
    put32(slot + 8, start);
    put32(slot + 12, sectors);
    table[510] = 0x55;
    table[511] = 0xaa;
}

static void boot(unsigned char *sector, uint32_t start, uint32_t serial)
{
    sector[0] = 0xeb;
    sector[2] = 0x90;
    sector[12] = 2;
    sector[13] = 1;
    sector[14] = 32;
    sector[16] = 2;
    put32(sector + 28, start);
    put32(sector + 32, VOLUME_SECTORS);
    put32(sector + 36, 550);
    put32(sector + 44, 2);
    put32(sector + 67, serial);
    sector[510] = 0x55;
    sector[511] = 0xaa;
}

static void volume_label(unsigned char *root, const char name[11])
{
    memcpy(root, name, 11);
    root[11] = 8;
}

static int read_card(void *context, uint32_t lba, unsigned char *out)
{
    const struct Card *card = context;
    const unsigned char *sector;
    switch (lba) {
    case 0: sector = card->table; break;
    case EXTENDED: sector = card->ebr; break;
    case FIRST: sector = card->first_boot; break;
    case FIRST + 1132: sector = card->first_root; break;
    case LOGICAL: sector = card->logical_boot; break;
    case LOGICAL + 1132: sector = card->logical_root; break;
    default: assert(!"Unexpected sector read"); return 0;
    }
    memcpy(out, sector, 512);
    return 1;
}

static int read_card_boot_only(void *context, uint32_t lba, unsigned char *out)
{
    assert(lba == 0 || lba == EXTENDED || lba == FIRST || lba == LOGICAL);
    return read_card(context, lba, out);
}

int main(void)
{
    struct Card card = {0};
    struct ProxMemoryStickCatalog catalog;
    entry(card.table, 0, 0x0c, FIRST, VOLUME_SECTORS);
    entry(card.table, 3, 0x0f, EXTENDED, CARD - EXTENDED);
    entry(card.ebr, 0, 0x0c, LOGICAL - EXTENDED, VOLUME_SECTORS);
    boot(card.first_boot, FIRST, 41);
    boot(card.logical_boot, LOGICAL, 42);
    volume_label(card.first_root, "GAMES      ");
    volume_label(card.logical_root, "GAMES      ");

    assert(prox_ms_read_catalog(read_card, &card, CARD, &catalog));
    assert(catalog.count == 2 && !strcmp(catalog.volumes[0].label, "GAMES"));
    assert(!strcmp(catalog.volumes[1].label, "GAMES"));
    struct Fat32VolumeIdentity original = catalog.volumes[1];
    assert(prox_ms_find_volume(&catalog, &original) == 1);
    assert(prox_ms_read_boot_catalog(read_card_boot_only, &card, CARD, &catalog));
    assert(catalog.count == 2 && prox_ms_find_volume(&catalog, &original) == 1);
    volume_label(card.logical_root, "PHOTOS     ");
    assert(prox_ms_read_catalog(read_card, &card, CARD, &catalog));
    assert(!strcmp(catalog.volumes[1].label, "PHOTOS") && prox_ms_find_volume(&catalog, &original) == 1);
    card.logical_root[0] = 0;
    assert(prox_ms_read_catalog(read_card, &card, CARD, &catalog) && !catalog.volumes[1].label[0]);
    put32(card.logical_boot + 67, 43);
    assert(prox_ms_read_catalog(read_card, &card, CARD, &catalog) && prox_ms_find_volume(&catalog, &original) == -1);

    entry(card.ebr, 1, 0x0f, 2048, 5000);
    assert(!prox_ms_read_catalog(read_card, &card, CARD, &catalog) && !catalog.count);
    assert(!prox_ms_read_boot_catalog(read_card_boot_only, &card, CARD, &catalog) && !catalog.count);
    entry(card.table, 3, 0x0f, FIRST + 1, 2000);
    assert(!prox_ms_read_catalog(read_card, &card, CARD, &catalog) && !catalog.count);
    entry(card.table, 3, 0, 0, 0);
    assert(prox_ms_read_catalog(read_card, &card, CARD, &catalog) && catalog.count == 1);
    assert(!prox_ms_read_catalog(read_card, &card, FIRST + VOLUME_SECTORS - 1, &catalog) && !catalog.count);
    puts("PASS catalog: dynamic labels, duplicate names, unlabeled, identity, EBR and bounds");
    return 0;
}
