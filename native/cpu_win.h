#ifndef INSPECTOR_CPU_WIN_H
#define INSPECTOR_CPU_WIN_H

/* Per-logical-processor usage from NtQuerySystemInformation(SystemProcessorPerformanceInformation). */

int inspector_cpu_core_count(void);
int inspector_cpu_core_refresh(void);
double inspector_cpu_core_usage(int index);

#endif
