// Minimal Windows process FFI shim for Blood System Inspector.
// Snapshots running processes with Toolhelp32, caches per-process name, path,
// memory counters, and CPU times. A shared lock makes the cached snapshot safe
// for concurrent readers. Termination requires an explicit confirmed call from
// Blood and returns the Win32 error code (0 on success).

#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process_win.h"

#define INSPECTOR_MAX_PROCESSES 2048

typedef struct {
    uint32_t pid;
    uint32_t parent_pid;
    uint32_t thread_count;
    char name[260];
    char path[1024];
    int has_path;
    uint64_t working_set;
    uint64_t private_bytes;
    int has_memory;
    uint64_t cpu_ticks;
    int has_times;
} ProcessCache;

static ProcessCache g_processes[INSPECTOR_MAX_PROCESSES];
static int g_process_count = 0;
static SRWLOCK g_process_lock = SRWLOCK_INIT;

static void wide_to_utf8(const WCHAR *src, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!src || !src[0]) return;
    WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, (int)cap, NULL, NULL);
    dst[cap - 1] = '\0';
}

static int copy_text(const char *src, uint8_t *buf, uint32_t cap) {
    if (!buf || cap == 0) return -1;
    buf[0] = 0;
    if (!src) return -1;
    size_t len = strlen(src);
    if (len >= cap) len = cap - 1;
    memcpy(buf, src, len);
    buf[len] = 0;
    return (int)len;
}

int inspector_process_refresh(void) {
    AcquireSRWLockExclusive(&g_process_lock);
    g_process_count = 0;
    int result = -1;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe;
        ZeroMemory(&pe, sizeof(pe));
        pe.dwSize = (DWORD)sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                if (g_process_count >= INSPECTOR_MAX_PROCESSES) break;
                ProcessCache *p = &g_processes[g_process_count];
                ZeroMemory(p, sizeof(*p));
                p->pid = (uint32_t)pe.th32ProcessID;
                p->parent_pid = (uint32_t)pe.th32ParentProcessID;
                p->thread_count = (uint32_t)pe.cntThreads;
                wide_to_utf8(pe.szExeFile, p->name, sizeof(p->name));

                HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pe.th32ProcessID);
                if (!h) h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
                if (h) {
                    WCHAR wpath[1024];
                    DWORD wlen = (DWORD)(sizeof(wpath) / sizeof(wpath[0]));
                    wpath[0] = L'\0';
                    if (QueryFullProcessImageNameW(h, 0, wpath, &wlen)) {
                        wpath[sizeof(wpath) / sizeof(wpath[0]) - 1] = L'\0';
                        wide_to_utf8(wpath, p->path, sizeof(p->path));
                        p->has_path = p->path[0] != '\0';
                    }
                    PROCESS_MEMORY_COUNTERS_EX pmc;
                    ZeroMemory(&pmc, sizeof(pmc));
                    pmc.cb = (DWORD)sizeof(pmc);
                    if (K32GetProcessMemoryInfo(h, (PROCESS_MEMORY_COUNTERS *)&pmc, (DWORD)sizeof(pmc))) {
                        p->working_set = (uint64_t)pmc.WorkingSetSize;
                        p->private_bytes = (uint64_t)pmc.PrivateUsage;
                        p->has_memory = 1;
                    }
                    FILETIME creation;
                    FILETIME exit_time;
                    FILETIME kernel;
                    FILETIME user;
                    ZeroMemory(&creation, sizeof(creation));
                    ZeroMemory(&exit_time, sizeof(exit_time));
                    ZeroMemory(&kernel, sizeof(kernel));
                    ZeroMemory(&user, sizeof(user));
                    if (GetProcessTimes(h, &creation, &exit_time, &kernel, &user)) {
                        uint64_t k = ((uint64_t)kernel.dwHighDateTime << 32) | (uint64_t)kernel.dwLowDateTime;
                        uint64_t u = ((uint64_t)user.dwHighDateTime << 32) | (uint64_t)user.dwLowDateTime;
                        p->cpu_ticks = k + u;
                        p->has_times = 1;
                    }
                    CloseHandle(h);
                }
                g_process_count++;
            } while (Process32NextW(snap, &pe));
            result = g_process_count;
        }
        CloseHandle(snap);
    }
    ReleaseSRWLockExclusive(&g_process_lock);
    return result;
}

int inspector_process_count(void) {
    AcquireSRWLockShared(&g_process_lock);
    int count = g_process_count;
    ReleaseSRWLockShared(&g_process_lock);
    return count;
}

static ProcessCache *process_at_locked(int index) {
    if (index < 0 || index >= g_process_count) return NULL;
    return &g_processes[index];
}

uint32_t inspector_process_pid(int index) {
    AcquireSRWLockShared(&g_process_lock);
    ProcessCache *p = process_at_locked(index);
    uint32_t value = p ? p->pid : 0u;
    ReleaseSRWLockShared(&g_process_lock);
    return value;
}

uint32_t inspector_process_parent_pid(int index) {
    AcquireSRWLockShared(&g_process_lock);
    ProcessCache *p = process_at_locked(index);
    uint32_t value = p ? p->parent_pid : 0u;
    ReleaseSRWLockShared(&g_process_lock);
    return value;
}

uint32_t inspector_process_thread_count(int index) {
    AcquireSRWLockShared(&g_process_lock);
    ProcessCache *p = process_at_locked(index);
    uint32_t value = p ? p->thread_count : 0u;
    ReleaseSRWLockShared(&g_process_lock);
    return value;
}

int inspector_process_name(int index, uint8_t *buf, uint32_t cap) {
    AcquireSRWLockShared(&g_process_lock);
    ProcessCache *p = process_at_locked(index);
    int result = p ? copy_text(p->name, buf, cap) : -1;
    ReleaseSRWLockShared(&g_process_lock);
    return result;
}

int inspector_process_path(int index, uint8_t *buf, uint32_t cap) {
    AcquireSRWLockShared(&g_process_lock);
    ProcessCache *p = process_at_locked(index);
    int result = (p && p->has_path) ? copy_text(p->path, buf, cap) : -1;
    ReleaseSRWLockShared(&g_process_lock);
    return result;
}

int inspector_process_memory(int index, uint64_t *out_working_set, uint64_t *out_private) {
    AcquireSRWLockShared(&g_process_lock);
    ProcessCache *p = process_at_locked(index);
    int result = (p && p->has_memory) ? 1 : 0;
    if (result) {
        if (out_working_set) *out_working_set = p->working_set;
        if (out_private) *out_private = p->private_bytes;
    }
    ReleaseSRWLockShared(&g_process_lock);
    return result;
}

int inspector_process_cpu_time(int index, uint64_t *out_ticks) {
    AcquireSRWLockShared(&g_process_lock);
    ProcessCache *p = process_at_locked(index);
    int result = (p && p->has_times) ? 1 : 0;
    if (result && out_ticks) *out_ticks = p->cpu_ticks;
    ReleaseSRWLockShared(&g_process_lock);
    return result;
}

uint32_t inspector_current_pid(void) {
    return (uint32_t)GetCurrentProcessId();
}

uint32_t inspector_process_terminate(uint32_t pid) {
    if (pid == 0u) return ERROR_INVALID_PARAMETER;
    HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, (DWORD)pid);
    if (!h) return (uint32_t)GetLastError();
    BOOL ok = TerminateProcess(h, 1u);
    uint32_t err = ok ? 0u : (uint32_t)GetLastError();
    CloseHandle(h);
    return err;
}
