#ifndef INSPECTOR_GPU_WIN_H
#define INSPECTOR_GPU_WIN_H

#include <stdint.h>

/* Minimal C ABI over DXGI, PDH GPU counters, and optional NVML.
 * All hardware classification and presentation lives in Blood. */

int inspector_gpu_count(void);
int inspector_gpu_name(int index, uint8_t *buf, uint32_t cap);
uint32_t inspector_gpu_vendor_id(int index);
uint32_t inspector_gpu_device_id(int index);
uint64_t inspector_gpu_dedicated_video_memory(int index);
uint64_t inspector_gpu_shared_system_memory(int index);
int inspector_gpu_driver_version(int index, uint8_t *buf, uint32_t cap);
int inspector_gpu_driver_date(int index, uint8_t *buf, uint32_t cap);
int inspector_gpu_utilization(int index, double *out_percent);
int inspector_gpu_memory_usage(int index, uint64_t *out_bytes);
int inspector_gpu_temperature(int index, double *out_celsius);
int inspector_gpu_fan(int index, uint32_t *out_percent);

#endif
