#ifndef INSPECTOR_NETWORK_WIN_H
#define INSPECTOR_NETWORK_WIN_H

#include <stdint.h>

/* Minimal C ABI over Windows IP Helper network adapters and interface counters. */

int inspector_network_refresh(void);
int inspector_network_count(void);
int inspector_network_name(int index, uint8_t *buf, uint32_t cap);
int inspector_network_mac(int index, uint8_t *buf, uint32_t cap);
int inspector_network_ipv4(int index, uint8_t *buf, uint32_t cap);
uint32_t inspector_network_if_type(int index);
uint32_t inspector_network_oper_status(int index);
uint64_t inspector_network_link_speed_bps(int index);
uint64_t inspector_network_receive_bytes(int index);
uint64_t inspector_network_transmit_bytes(int index);

#endif
