// Minimal Windows GPU FFI shim for Blood System Inspector.
// Owns COM/DXGI calls, PDH GPU counter queries, and optional NVML loading so
// Blood code only calls plain C functions with scalar or byte-buffer results.

#include <windows.h>
#include <initguid.h>
#include <dxgi1_6.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "gpu_win.h"

#define INSPECTOR_MAX_GPUS 16
#define INSPECTOR_MAX_NVML 16

typedef struct {
    LUID luid;
    uint32_t vendor_id;
    uint32_t device_id;
    uint64_t dedicated_video_memory;
    uint64_t shared_system_memory;
    char name[256];
    char driver_version[128];
    char driver_date[64];
} AdapterInfo;

static AdapterInfo g_adapters[INSPECTOR_MAX_GPUS];
static int g_adapter_count = -1;
static INIT_ONCE g_adapter_once = INIT_ONCE_STATIC_INIT;

static void copy_cstr(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t len = strlen(src);
    if (len >= cap) len = cap - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static void trim_trailing(char *s) {
    if (!s) return;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = '\0';
    }
}

static void wide_to_utf8(const WCHAR *src, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!src || !src[0]) return;
    int n = WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, (int)cap, NULL, NULL);
    if (n <= 0) dst[0] = '\0';
    dst[cap - 1] = '\0';
    trim_trailing(dst);
}

static int contains_ci(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return 0;
    size_t n = strlen(needle);
    for (const char *p = hay; *p; p++) {
        if (_strnicmp(p, needle, n) == 0) return 1;
    }
    return 0;
}

static void read_reg_sz_utf8(HKEY key, const WCHAR *name, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    WCHAR wbuf[512];
    DWORD bytes = sizeof(wbuf);
    DWORD type = 0;
    if (RegQueryValueExW(key, name, NULL, &type, (LPBYTE)wbuf, &bytes) != ERROR_SUCCESS) return;
    if (type != REG_SZ && type != REG_EXPAND_SZ) return;
    if (bytes < sizeof(WCHAR)) return;
    size_t units = bytes / sizeof(WCHAR);
    if (units > 511) units = 511;
    wbuf[units] = L'\0';
    if (type == REG_EXPAND_SZ) {
        WCHAR expanded[1024];
        DWORD n = ExpandEnvironmentStringsW(wbuf, expanded, 1024);
        if (n > 0 && n <= 1024) {
            wide_to_utf8(expanded, out, cap);
            return;
        }
    }
    wide_to_utf8(wbuf, out, cap);
}

static void lookup_driver_info(uint32_t vendor_id, uint32_t device_id, char *version, size_t version_cap, char *date, size_t date_cap) {
    version[0] = '\0';
    date[0] = '\0';
    char needle[64];
    snprintf(needle, sizeof(needle), "VEN_%04X&DEV_%04X", (unsigned)vendor_id, (unsigned)device_id);

    HKEY class_key = NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}",
                      0, KEY_READ, &class_key) != ERROR_SUCCESS) {
        return;
    }

    for (DWORD i = 0; i < 256; i++) {
        WCHAR subname[256];
        DWORD sublen = 256;
        if (RegEnumKeyExW(class_key, i, subname, &sublen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        HKEY sub = NULL;
        if (RegOpenKeyExW(class_key, subname, 0, KEY_READ, &sub) != ERROR_SUCCESS) continue;

        char matching[256];
        read_reg_sz_utf8(sub, L"MatchingDeviceId", matching, sizeof(matching));
        int hit = (matching[0] != '\0') && contains_ci(matching, needle);
        if (hit) {
            char v[128];
            char d[64];
            read_reg_sz_utf8(sub, L"DriverVersion", v, sizeof(v));
            read_reg_sz_utf8(sub, L"DriverDate", d, sizeof(d));
            if (v[0] != '\0') {
                copy_cstr(version, version_cap, v);
                copy_cstr(date, date_cap, d);
                RegCloseKey(sub);
                break;
            }
        }
        RegCloseKey(sub);
    }
    RegCloseKey(class_key);
}

static BOOL CALLBACK init_adapters_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    g_adapter_count = 0;
    IDXGIFactory1 *factory = NULL;
    HRESULT hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&factory);
    if (FAILED(hr) || !factory) {
        g_adapter_count = -1;
        return TRUE;
    }
    for (UINT i = 0; i < INSPECTOR_MAX_GPUS; i++) {
        IDXGIAdapter1 *adapter = NULL;
        hr = factory->lpVtbl->EnumAdapters1(factory, i, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr) || !adapter) break;
        DXGI_ADAPTER_DESC1 desc;
        ZeroMemory(&desc, sizeof(desc));
        if (SUCCEEDED(adapter->lpVtbl->GetDesc1(adapter, &desc))) {
            if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
                AdapterInfo *a = &g_adapters[g_adapter_count];
                ZeroMemory(a, sizeof(*a));
                a->luid = desc.AdapterLuid;
                a->vendor_id = desc.VendorId;
                a->device_id = desc.DeviceId;
                a->dedicated_video_memory = (uint64_t)desc.DedicatedVideoMemory;
                a->shared_system_memory = (uint64_t)desc.SharedSystemMemory;
                wide_to_utf8(desc.Description, a->name, sizeof(a->name));
                lookup_driver_info(desc.VendorId, desc.DeviceId, a->driver_version, sizeof(a->driver_version), a->driver_date, sizeof(a->driver_date));
                g_adapter_count++;
            }
        }
        adapter->lpVtbl->Release(adapter);
    }
    factory->lpVtbl->Release(factory);
    return TRUE;
}

static int ensure_adapters(void) {
    InitOnceExecuteOnce(&g_adapter_once, init_adapters_cb, NULL, NULL);
    return g_adapter_count;
}

static AdapterInfo *adapter_at(int index) {
    int count = ensure_adapters();
    if (count <= 0 || index < 0 || index >= count) return NULL;
    return &g_adapters[index];
}

int inspector_gpu_count(void) {
    return ensure_adapters();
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

int inspector_gpu_name(int index, uint8_t *buf, uint32_t cap) {
    AdapterInfo *a = adapter_at(index);
    if (!a) return -1;
    return copy_text(a->name, buf, cap);
}

uint32_t inspector_gpu_vendor_id(int index) {
    AdapterInfo *a = adapter_at(index);
    return a ? a->vendor_id : 0u;
}

uint32_t inspector_gpu_device_id(int index) {
    AdapterInfo *a = adapter_at(index);
    return a ? a->device_id : 0u;
}

uint64_t inspector_gpu_dedicated_video_memory(int index) {
    AdapterInfo *a = adapter_at(index);
    return a ? a->dedicated_video_memory : 0u;
}

uint64_t inspector_gpu_shared_system_memory(int index) {
    AdapterInfo *a = adapter_at(index);
    return a ? a->shared_system_memory : 0u;
}

int inspector_gpu_driver_version(int index, uint8_t *buf, uint32_t cap) {
    AdapterInfo *a = adapter_at(index);
    if (!a || a->driver_version[0] == '\0') return -1;
    return copy_text(a->driver_version, buf, cap);
}

int inspector_gpu_driver_date(int index, uint8_t *buf, uint32_t cap) {
    AdapterInfo *a = adapter_at(index);
    if (!a || a->driver_date[0] == '\0') return -1;
    return copy_text(a->driver_date, buf, cap);
}

/* ---------- PDH GPU counters ---------- */

static const WCHAR *find_ci_w(const WCHAR *hay, const WCHAR *needle) {
    if (!hay || !needle) return NULL;
    size_t n = wcslen(needle);
    for (const WCHAR *p = hay; *p; p++) {
        if (_wcsnicmp(p, needle, n) == 0) return p;
    }
    return NULL;
}

static int parse_gpu_instance(const WCHAR *name, LUID *luid, unsigned int *phys, unsigned int *eng) {
    if (!name) return 0;
    const WCHAR *p = find_ci_w(name, L"luid_0x");
    if (!p) return 0;
    p += 7;
    WCHAR *end = NULL;
    unsigned long hi = wcstoul(p, &end, 16);
    if (end == p) return 0;
    p = end;
    if (p[0] != L'_' || p[1] != L'0' || (p[2] != L'x' && p[2] != L'X')) return 0;
    p += 3;
    unsigned long lo = wcstoul(p, &end, 16);
    if (end == p) return 0;
    if (luid) {
        luid->HighPart = (LONG)hi;
        luid->LowPart = (DWORD)lo;
    }
    if (phys) *phys = 0;
    if (eng) *eng = 0;
    const WCHAR *pp = find_ci_w(p, L"_phys_");
    if (pp && phys) *phys = (unsigned int)wcstoul(pp + 6, NULL, 10);
    const WCHAR *pe = find_ci_w(p, L"_eng_");
    if (pe && eng) *eng = (unsigned int)wcstoul(pe + 5, NULL, 10);
    return 1;
}

static int luid_equal(const LUID *a, const LUID *b) {
    return a && b && a->LowPart == b->LowPart && a->HighPart == b->HighPart;
}

static int pdh_get_items(PDH_HCOUNTER counter, PDH_FMT_COUNTERVALUE_ITEM_W **out_items, DWORD *out_count) {
    *out_items = NULL;
    *out_count = 0;
    DWORD size = 0;
    DWORD count = 0;
    PDH_STATUS st = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &size, &count, NULL);
    if (st != PDH_MORE_DATA && st != ERROR_SUCCESS) return 0;
    if (size == 0 || count == 0) return 1;
    PDH_FMT_COUNTERVALUE_ITEM_W *items = (PDH_FMT_COUNTERVALUE_ITEM_W *)malloc(size);
    if (!items) return 0;
    st = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &size, &count, items);
    if (st != ERROR_SUCCESS) {
        free(items);
        return 0;
    }
    *out_items = items;
    *out_count = count;
    return 1;
}

static int gpu_utilization_pdh(const LUID *target, double *out_percent) {
    PDH_HQUERY query = NULL;
    PDH_HCOUNTER counter = NULL;
    if (PdhOpenQueryW(NULL, 0, &query) != ERROR_SUCCESS) return 0;
    if (PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &counter) != ERROR_SUCCESS) {
        PdhCloseQuery(query);
        return 0;
    }
    if (PdhCollectQueryData(query) != ERROR_SUCCESS) {
        PdhCloseQuery(query);
        return 0;
    }
    Sleep(100);
    if (PdhCollectQueryData(query) != ERROR_SUCCESS) {
        PdhCloseQuery(query);
        return 0;
    }
    PDH_FMT_COUNTERVALUE_ITEM_W *items = NULL;
    DWORD count = 0;
    if (!pdh_get_items(counter, &items, &count)) {
        PdhCloseQuery(query);
        return 0;
    }
    enum { MAX_BUCKETS = 256 };
    unsigned int bucket_phys[MAX_BUCKETS];
    unsigned int bucket_eng[MAX_BUCKETS];
    double bucket_sum[MAX_BUCKETS];
    size_t buckets = 0;
    for (DWORD i = 0; i < count; i++) {
        PDH_FMT_COUNTERVALUE *v = &items[i].FmtValue;
        if (v->CStatus != PDH_CSTATUS_VALID_DATA && v->CStatus != PDH_CSTATUS_NEW_DATA) continue;
        double value = v->doubleValue;
        if (!(value > 0.0)) continue;
        LUID luid;
        unsigned int phys = 0;
        unsigned int eng = 0;
        if (!parse_gpu_instance(items[i].szName, &luid, &phys, &eng)) continue;
        if (!luid_equal(&luid, target)) continue;
        size_t slot = buckets;
        for (size_t j = 0; j < buckets; j++) {
            if (bucket_phys[j] == phys && bucket_eng[j] == eng) {
                slot = j;
                break;
            }
        }
        if (slot == buckets) {
            if (buckets >= MAX_BUCKETS) continue;
            bucket_phys[buckets] = phys;
            bucket_eng[buckets] = eng;
            bucket_sum[buckets] = 0.0;
            buckets++;
        }
        bucket_sum[slot] += value;
    }
    free(items);
    PdhCloseQuery(query);
    double busiest = 0.0;
    for (size_t i = 0; i < buckets; i++) {
        if (bucket_sum[i] > busiest) busiest = bucket_sum[i];
    }
    if (busiest < 0.0) busiest = 0.0;
    if (busiest > 100.0) busiest = 100.0;
    *out_percent = busiest;
    return 1;
}

static int gpu_memory_pdh(const LUID *target, uint64_t *out_bytes) {
    PDH_HQUERY query = NULL;
    PDH_HCOUNTER counter = NULL;
    if (PdhOpenQueryW(NULL, 0, &query) != ERROR_SUCCESS) return 0;
    if (PdhAddEnglishCounterW(query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &counter) != ERROR_SUCCESS) {
        PdhCloseQuery(query);
        return 0;
    }
    if (PdhCollectQueryData(query) != ERROR_SUCCESS) {
        PdhCloseQuery(query);
        return 0;
    }
    PDH_FMT_COUNTERVALUE_ITEM_W *items = NULL;
    DWORD count = 0;
    if (!pdh_get_items(counter, &items, &count)) {
        PdhCloseQuery(query);
        return 0;
    }
    int found = 0;
    uint64_t bytes = 0;
    for (DWORD i = 0; i < count; i++) {
        PDH_FMT_COUNTERVALUE *v = &items[i].FmtValue;
        if (v->CStatus != PDH_CSTATUS_VALID_DATA && v->CStatus != PDH_CSTATUS_NEW_DATA) continue;
        LUID luid;
        if (!parse_gpu_instance(items[i].szName, &luid, NULL, NULL)) continue;
        if (!luid_equal(&luid, target)) continue;
        double val = v->doubleValue;
        if (!(val >= 0.0)) continue;
        bytes = (uint64_t)(val + 0.5);
        found = 1;
        break;
    }
    free(items);
    PdhCloseQuery(query);
    if (!found) return 0;
    *out_bytes = bytes;
    return 1;
}

/* ---------- Optional NVML sensors (NVIDIA only) ---------- */

typedef int (*nvml_init_t)(void);
typedef int (*nvml_count_t)(unsigned int *);
typedef int (*nvml_handle_t)(unsigned int, void **);
typedef int (*nvml_name_t)(void *, char *, unsigned int);
typedef int (*nvml_temp_t)(void *, int, unsigned int *);
typedef int (*nvml_fan_t)(void *, unsigned int *);

typedef struct {
    unsigned int gpu;
    unsigned int memory;
} NvmlUtilization;

typedef struct {
    unsigned long long total;
    unsigned long long free;
    unsigned long long used;
} NvmlMemory;

typedef int (*nvml_util_t)(void *, NvmlUtilization *);
typedef int (*nvml_mem_t)(void *, NvmlMemory *);

typedef struct {
    int loaded;
    int count;
    char names[INSPECTOR_MAX_NVML][128];
    HMODULE lib;
    nvml_count_t get_count;
    nvml_handle_t get_handle;
    nvml_name_t get_name;
    nvml_temp_t get_temp;
    nvml_fan_t get_fan;
    nvml_util_t get_util;
    nvml_mem_t get_mem;
} NvmlState;

static NvmlState g_nvml;
static INIT_ONCE g_nvml_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK nvml_init_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    g_nvml.loaded = 0;
    HMODULE lib = LoadLibraryW(L"nvml.dll");
    if (!lib) lib = LoadLibraryW(L"C:\\Program Files\\NVIDIA Corporation\\NVSMI\\nvml.dll");
    if (!lib) return TRUE;
    nvml_init_t init_fn = NULL;
    *(FARPROC *)&init_fn = GetProcAddress(lib, "nvmlInit_v2");
    *(FARPROC *)&g_nvml.get_count = GetProcAddress(lib, "nvmlDeviceGetCount_v2");
    *(FARPROC *)&g_nvml.get_handle = GetProcAddress(lib, "nvmlDeviceGetHandleByIndex_v2");
    *(FARPROC *)&g_nvml.get_name = GetProcAddress(lib, "nvmlDeviceGetName");
    *(FARPROC *)&g_nvml.get_temp = GetProcAddress(lib, "nvmlDeviceGetTemperature");
    *(FARPROC *)&g_nvml.get_fan = GetProcAddress(lib, "nvmlDeviceGetFanSpeed");
    *(FARPROC *)&g_nvml.get_util = GetProcAddress(lib, "nvmlDeviceGetUtilizationRates");
    *(FARPROC *)&g_nvml.get_mem = GetProcAddress(lib, "nvmlDeviceGetMemoryInfo");
    if (!init_fn || !g_nvml.get_count || !g_nvml.get_handle || !g_nvml.get_name) return TRUE;
    if (init_fn() != 0) return TRUE;
    unsigned int count = 0;
    if (g_nvml.get_count(&count) != 0) return TRUE;
    g_nvml.lib = lib;
    if (count > INSPECTOR_MAX_NVML) count = INSPECTOR_MAX_NVML;
    g_nvml.count = (int)count;
    for (unsigned int i = 0; i < count; i++) {
        void *dev = NULL;
        g_nvml.names[i][0] = '\0';
        if (g_nvml.get_handle(i, &dev) == 0 && dev) {
            g_nvml.get_name(dev, g_nvml.names[i], sizeof(g_nvml.names[i]));
            trim_trailing(g_nvml.names[i]);
        }
    }
    g_nvml.loaded = 1;
    return TRUE;
}

static int nvml_index_for_adapter(int index) {
    AdapterInfo *a = adapter_at(index);
    if (!a || a->vendor_id != 0x10DEu) return -1;
    InitOnceExecuteOnce(&g_nvml_once, nvml_init_cb, NULL, NULL);
    if (!g_nvml.loaded || g_nvml.count <= 0) return -1;
    int match = -1;
    int matches = 0;
    for (int i = 0; i < g_nvml.count; i++) {
        if (_stricmp(g_nvml.names[i], a->name) == 0) {
            match = i;
            matches++;
        }
    }
    if (matches == 1) return match;
    int nv_adapters = 0;
    int only = -1;
    for (int i = 0; i < g_adapter_count; i++) {
        if (g_adapters[i].vendor_id == 0x10DEu) {
            nv_adapters++;
            only = i;
        }
    }
    if (nv_adapters == 1 && g_nvml.count == 1 && only == index) return 0;
    return -1;
}

static int nvml_handle_for_adapter(int index, void **out_dev) {
    *out_dev = NULL;
    int ni = nvml_index_for_adapter(index);
    if (ni < 0 || !g_nvml.get_handle) return 0;
    void *dev = NULL;
    if (g_nvml.get_handle((unsigned int)ni, &dev) != 0 || !dev) return 0;
    *out_dev = dev;
    return 1;
}

int inspector_gpu_utilization(int index, double *out_percent) {
    if (!out_percent) return 0;
    *out_percent = 0.0;
    AdapterInfo *a = adapter_at(index);
    if (!a) return 0;
    if (gpu_utilization_pdh(&a->luid, out_percent)) return 1;
    void *dev = NULL;
    if (nvml_handle_for_adapter(index, &dev) && g_nvml.get_util) {
        NvmlUtilization util = {0, 0};
        if (g_nvml.get_util(dev, &util) == 0) {
            *out_percent = (double)util.gpu;
            return 1;
        }
    }
    return 0;
}

int inspector_gpu_memory_usage(int index, uint64_t *out_bytes) {
    if (!out_bytes) return 0;
    *out_bytes = 0;
    AdapterInfo *a = adapter_at(index);
    if (!a) return 0;
    if (gpu_memory_pdh(&a->luid, out_bytes)) return 1;
    void *dev = NULL;
    if (nvml_handle_for_adapter(index, &dev) && g_nvml.get_mem) {
        NvmlMemory mem = {0, 0, 0};
        if (g_nvml.get_mem(dev, &mem) == 0) {
            *out_bytes = (uint64_t)mem.used;
            return 1;
        }
    }
    return 0;
}

int inspector_gpu_temperature(int index, double *out_celsius) {
    if (!out_celsius) return 0;
    *out_celsius = 0.0;
    void *dev = NULL;
    if (!nvml_handle_for_adapter(index, &dev) || !g_nvml.get_temp) return 0;
    unsigned int temp = 0;
    if (g_nvml.get_temp(dev, 0 /* NVML_TEMPERATURE_GPU */, &temp) != 0) return 0;
    *out_celsius = (double)temp;
    return 1;
}

int inspector_gpu_fan(int index, uint32_t *out_percent) {
    if (!out_percent) return 0;
    *out_percent = 0;
    void *dev = NULL;
    if (!nvml_handle_for_adapter(index, &dev) || !g_nvml.get_fan) return 0;
    unsigned int speed = 0;
    if (g_nvml.get_fan(dev, &speed) != 0) return 0;
    *out_percent = (uint32_t)speed;
    return 1;
}

