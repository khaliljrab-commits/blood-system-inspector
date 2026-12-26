// Minimal per-core CPU shim: NtQuerySystemInformation class 8
// (SystemProcessorPerformanceInformation) deltas give each logical core's
// busy share without requiring admin rights or a kernel driver.

#include <windows.h>
#include <stdint.h>
#include <string.h>

#include "cpu_win.h"

#define INSPECTOR_MAX_CORES 256
#define INSPECTOR_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION 8u

typedef LONG (NTAPI *NtQuerySystemInformationFn)(ULONG cls, PVOID buf, ULONG len, PULONG ret);

typedef struct {
    LARGE_INTEGER IdleTime;
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER DpcTime;
    LARGE_INTEGER InterruptTime;
    ULONG InterruptCount;
    ULONG Reserved;
} ProcPerf;

static SRWLOCK g_core_lock = SRWLOCK_INIT;
static int g_core_count = 0;
static int g_have_prev = 0;
static uint64_t g_prev_idle[INSPECTOR_MAX_CORES];
static uint64_t g_prev_total[INSPECTOR_MAX_CORES];
static double g_usage[INSPECTOR_MAX_CORES];

static NtQuerySystemInformationFn load_query(void) {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) ntdll = LoadLibraryW(L"ntdll.dll");
    if (!ntdll) return NULL;
    return (NtQuerySystemInformationFn)(void *)GetProcAddress(ntdll, "NtQuerySystemInformation");
}

int inspector_cpu_core_count(void) {
    DWORD count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (count == 0) count = 1;
    if (count > INSPECTOR_MAX_CORES) count = INSPECTOR_MAX_CORES;
    return (int)count;
}

int inspector_cpu_core_refresh(void) {
    NtQuerySystemInformationFn query = load_query();
    if (!query) return 0;
    int count = inspector_cpu_core_count();
    ProcPerf perf[INSPECTOR_MAX_CORES];
    ZeroMemory(perf, sizeof(perf));
    ULONG returned = 0;
    LONG status = query(INSPECTOR_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION, perf,
                        (ULONG)(sizeof(ProcPerf) * (size_t)count), &returned);
    if (status < 0) return 0;
    int got = (int)(returned / sizeof(ProcPerf));
    if (got <= 0) return 0;
    if (got > count) got = count;

    AcquireSRWLockExclusive(&g_core_lock);
    g_core_count = got;
    for (int i = 0; i < got; i++) {
        uint64_t idle = (uint64_t)perf[i].IdleTime.QuadPart;
        uint64_t total = (uint64_t)(perf[i].KernelTime.QuadPart + perf[i].UserTime.QuadPart);
        if (!g_have_prev) {
            g_usage[i] = 0.0;
        } else if (total > g_prev_total[i] && idle >= g_prev_idle[i]) {
            uint64_t d_total = total - g_prev_total[i];
            uint64_t d_idle = idle - g_prev_idle[i];
            double busy = 1.0 - ((double)d_idle / (double)d_total);
            if (busy < 0.0) busy = 0.0;
            if (busy > 1.0) busy = 1.0;
            g_usage[i] = busy * 100.0;
        } else {
            g_usage[i] = 0.0;
        }
        g_prev_idle[i] = idle;
        g_prev_total[i] = total;
    }
    g_have_prev = 1;
    ReleaseSRWLockExclusive(&g_core_lock);
    return 1;
}

double inspector_cpu_core_usage(int index) {
    AcquireSRWLockShared(&g_core_lock);
    double value = 0.0;
    if (index >= 0 && index < g_core_count) value = g_usage[index];
    ReleaseSRWLockShared(&g_core_lock);
    return value;
}
