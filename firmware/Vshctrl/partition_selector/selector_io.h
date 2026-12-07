/* GPL-3.0-or-later */
#ifndef PROX_PARTITION_SELECTOR_IO_H
#define PROX_PARTITION_SELECTOR_IO_H

#include "partition_view.h"
#include "stock_reader.h"

extern volatile int selector_card_changed;
extern struct StockReader selector_reader;

int partition_slot_read(void *context, uint32_t lba, unsigned char *buffer);
int partition_slot_start(void);
int partition_slot_stop(void);
int partition_slot_current(void);
int partition_backing_install(const struct PartitionView *partition);
int partition_backing_retarget(const struct PartitionView *partition);
int partition_backing_remove(void);
int partition_backing_open(void);
int partition_backing_is_open(void);
int partition_backing_matches(const struct PartitionView *partition);
void partition_backing_interrupt_reads(int interrupt);


#endif
