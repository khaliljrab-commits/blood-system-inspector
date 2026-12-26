#ifndef INSPECTOR_STORAGE_WIN_H
#define INSPECTOR_STORAGE_WIN_H

#include <stdint.h>

/* Minimal C ABI over Windows logical drives, disk I/O counters, and SMART/NVMe queries. */

int inspector_storage_drive_count(void);
int inspector_storage_drive_root(int index, uint8_t *buf, uint32_t cap);
uint32_t inspector_storage_drive_kind(int index);
int inspector_storage_drive_space(int index, uint64_t *out_total, uint64_t *out_available, uint64_t *out_total_free);
int inspector_storage_drive_label(int index, uint8_t *buf, uint32_t cap);
int inspector_storage_drive_filesystem(int index, uint8_t *buf, uint32_t cap);
int inspector_storage_drive_io(int index, uint64_t *out_read_bytes, uint64_t *out_write_bytes, uint64_t *out_read_count, uint64_t *out_write_count);
int inspector_storage_drive_physical(int index, int32_t *out_device, int32_t *out_partition);
int inspector_storage_physical_model(int device, uint8_t *buf, uint32_t cap);
uint32_t inspector_storage_physical_bus_type(int device);
int inspector_storage_physical_predict_failure(int device, uint32_t *out_predict);
int inspector_storage_physical_nvme_health(int device, uint8_t *buf, uint32_t cap);

#endif
