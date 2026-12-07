/* GPL-3.0-or-later */
#ifndef PROX_PARTITION_SELECTOR_ROUTE_H
#define PROX_PARTITION_SELECTOR_ROUTE_H

int partition_route_install(void);
int partition_route_remove(void);
int partition_route_clear_read_only(void);
void partition_route_select(int alternate);


#endif
