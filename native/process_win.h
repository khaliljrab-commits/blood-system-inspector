#ifndef INSPECTOR_PROCESS_WIN_H
#define INSPECTOR_PROCESS_WIN_H

#include <stdint.h>

/* Minimal C ABI over Toolhelp32 + process queries and guarded termination. */

int inspector_process_refresh(void);
int inspector_process_count(void);
uint32_t inspector_process_pid(int index);
uint32_t inspector_process_parent_pid(int index);
uint32_t inspector_process_thread_count(int index);
int inspector_process_name(int index, uint8_t *buf, uint32_t cap);
int inspector_process_path(int index, uint8_t *buf, uint32_t cap);
int inspector_process_memory(int index, uint64_t *out_working_set, uint64_t *out_private);
int inspector_process_cpu_time(int index, uint64_t *out_ticks);
uint32_t inspector_current_pid(void);
uint32_t inspector_process_terminate(uint32_t pid);

#endif
