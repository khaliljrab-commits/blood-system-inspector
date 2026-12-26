// Minimal Windows storage FFI shim for Blood System Inspector.
// Enumerates logical drives, reads capacity/labels/filesystems, queries
// IOCTL_DISK_PERFORMANCE counters, maps volumes to physical disks, and
// retrieves ATA predict-failure or raw NVMe SMART/health log bytes.
// The root cache is protected by a shared lock for concurrent monitor readers.

#include <windows.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "storage_win.h"

#define INSPECTOR_MAX_ROOTS 32

static char g_roots[INSPECTOR_MAX_ROOTS][16];
static int g_root_count = 0;
static SRWLOCK g_storage_lock = SRWLOCK_INIT;

static void trim_trailing(char *s) {
    if (!s) return;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = '\0';
    }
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

static void refresh_roots(void) {
    g_root_count = 0;
    char buf[1024];
    DWORD n = GetLogicalDriveStringsA((DWORD)sizeof(buf), buf);
    if (n == 0 || n >= (DWORD)sizeof(buf)) return;
    size_t pos = 0;
    while (pos < (size_t)n && buf[pos] != '\0' && g_root_count < INSPECTOR_MAX_ROOTS) {
        const char *root = buf + pos;
        size_t len = strlen(root);
        if (len > 0 && len < 16) {
            memcpy(g_roots[g_root_count], root, len + 1);
            g_root_count++;
        }
        pos += len + 1;
    }
}

static const char *root_at_locked(int index) {
    if (index < 0 || index >= g_root_count) return NULL;
    return g_roots[index];
}

static int copy_root(int index, char *out, size_t cap) {
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    AcquireSRWLockShared(&g_storage_lock);
    const char *root = root_at_locked(index);
    int ok = 0;
    if (root) {
        size_t len = strlen(root);
        if (len < cap) {
            memcpy(out, root, len + 1);
            ok = 1;
        }
    }
    ReleaseSRWLockShared(&g_storage_lock);
    return ok;
}

static HANDLE open_volume(const char *root) {
    if (!root || strlen(root) < 2) return INVALID_HANDLE_VALUE;
    char dev[16];
    dev[0] = '\\';
    dev[1] = '\\';
    dev[2] = '.';
    dev[3] = '\\';
    dev[4] = root[0];
    dev[5] = root[1];
    dev[6] = '\0';
    return CreateFileA(dev, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
}

static HANDLE open_physical(int device) {
    if (device < 0) return INVALID_HANDLE_VALUE;
    char path[64];
    snprintf(path, sizeof(path), "\\\\.\\PhysicalDrive%d", device);
    return CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
}

int inspector_storage_drive_count(void) {
    AcquireSRWLockExclusive(&g_storage_lock);
    refresh_roots();
    int count = g_root_count;
    ReleaseSRWLockExclusive(&g_storage_lock);
    return count;
}

int inspector_storage_drive_root(int index, uint8_t *buf, uint32_t cap) {
    char root[16];
    if (!copy_root(index, root, sizeof(root))) return -1;
    return copy_text(root, buf, cap);
}

uint32_t inspector_storage_drive_kind(int index) {
    char root[16];
    if (!copy_root(index, root, sizeof(root))) return 0u;
    return (uint32_t)GetDriveTypeA(root);
}

int inspector_storage_drive_space(int index, uint64_t *out_total, uint64_t *out_available, uint64_t *out_total_free) {
    char root[16];
    if (!copy_root(index, root, sizeof(root))) return 0;
    ULARGE_INTEGER avail;
    ULARGE_INTEGER total;
    ULARGE_INTEGER total_free;
    ZeroMemory(&avail, sizeof(avail));
    ZeroMemory(&total, sizeof(total));
    ZeroMemory(&total_free, sizeof(total_free));
    if (!GetDiskFreeSpaceExA(root, &avail, &total, &total_free)) return 0;
    if (out_total) *out_total = (uint64_t)total.QuadPart;
    if (out_available) *out_available = (uint64_t)avail.QuadPart;
    if (out_total_free) *out_total_free = (uint64_t)total_free.QuadPart;
    return 1;
}

int inspector_storage_drive_label(int index, uint8_t *buf, uint32_t cap) {
    char root[16];
    if (!copy_root(index, root, sizeof(root))) return -1;
    char label[261];
    label[0] = '\0';
    if (!GetVolumeInformationA(root, label, (DWORD)sizeof(label), NULL, NULL, NULL, NULL, 0)) return -1;
    trim_trailing(label);
    return copy_text(label, buf, cap);
}

int inspector_storage_drive_filesystem(int index, uint8_t *buf, uint32_t cap) {
    char root[16];
    if (!copy_root(index, root, sizeof(root))) return -1;
    char fs[261];
    fs[0] = '\0';
    if (!GetVolumeInformationA(root, NULL, 0, NULL, NULL, NULL, fs, (DWORD)sizeof(fs))) return -1;
    trim_trailing(fs);
    return copy_text(fs, buf, cap);
}

int inspector_storage_drive_io(int index, uint64_t *out_read_bytes, uint64_t *out_write_bytes, uint64_t *out_read_count, uint64_t *out_write_count) {
    char root[16];
    if (!copy_root(index, root, sizeof(root))) return 0;
    HANDLE h = open_volume(root);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DISK_PERFORMANCE perf;
    ZeroMemory(&perf, sizeof(perf));
    DWORD ret = 0;
    BOOL ok = DeviceIoControl(h, IOCTL_DISK_PERFORMANCE, NULL, 0, &perf, (DWORD)sizeof(perf), &ret, NULL);
    CloseHandle(h);
    if (!ok) return 0;
    if (out_read_bytes) *out_read_bytes = (uint64_t)perf.BytesRead.QuadPart;
    if (out_write_bytes) *out_write_bytes = (uint64_t)perf.BytesWritten.QuadPart;
    if (out_read_count) *out_read_count = (uint64_t)perf.ReadCount;
    if (out_write_count) *out_write_count = (uint64_t)perf.WriteCount;
    return 1;
}

int inspector_storage_drive_physical(int index, int32_t *out_device, int32_t *out_partition) {
    char root[16];
    if (!copy_root(index, root, sizeof(root))) return 0;
    HANDLE h = open_volume(root);
    if (h == INVALID_HANDLE_VALUE) return 0;
    STORAGE_DEVICE_NUMBER sdn;
    ZeroMemory(&sdn, sizeof(sdn));
    DWORD ret = 0;
    BOOL ok = DeviceIoControl(h, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &sdn, (DWORD)sizeof(sdn), &ret, NULL);
    CloseHandle(h);
    if (!ok) return 0;
    if (out_device) *out_device = (int32_t)sdn.DeviceNumber;
    if (out_partition) *out_partition = (int32_t)sdn.PartitionNumber;
    return 1;
}

static int query_device_descriptor(int device, uint8_t *out, uint32_t out_cap, DWORD *out_len) {
    if (!out || out_cap < sizeof(STORAGE_DEVICE_DESCRIPTOR)) return 0;
    HANDLE h = open_physical(device);
    if (h == INVALID_HANDLE_VALUE) return 0;
    STORAGE_PROPERTY_QUERY query;
    ZeroMemory(&query, sizeof(query));
    query.PropertyId = StorageDeviceProperty;
    query.QueryType = PropertyStandardQuery;
    DWORD ret = 0;
    BOOL ok = DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &query, (DWORD)sizeof(query), out, out_cap, &ret, NULL);
    CloseHandle(h);
    if (!ok) return 0;
    if (out_len) *out_len = ret;
    return 1;
}

int inspector_storage_physical_model(int device, uint8_t *buf, uint32_t cap) {
    uint8_t out[1024];
    DWORD ret = 0;
    if (!query_device_descriptor(device, out, (uint32_t)sizeof(out), &ret)) return -1;
    STORAGE_DEVICE_DESCRIPTOR *desc = (STORAGE_DEVICE_DESCRIPTOR *)out;
    if (desc->ProductIdOffset == 0 || desc->ProductIdOffset >= ret) return -1;
    const char *model = (const char *)out + desc->ProductIdOffset;
    char text[256];
    copy_text(model, (uint8_t *)text, (uint32_t)sizeof(text));
    trim_trailing(text);
    return copy_text(text, buf, cap);
}

uint32_t inspector_storage_physical_bus_type(int device) {
    uint8_t out[1024];
    DWORD ret = 0;
    if (!query_device_descriptor(device, out, (uint32_t)sizeof(out), &ret)) return 0xFFFFFFFFu;
    STORAGE_DEVICE_DESCRIPTOR *desc = (STORAGE_DEVICE_DESCRIPTOR *)out;
    return (uint32_t)desc->BusType;
}

int inspector_storage_physical_predict_failure(int device, uint32_t *out_predict) {
    HANDLE h = open_physical(device);
    if (h == INVALID_HANDLE_VALUE) return 0;
    uint8_t out[4 + 512];
    ZeroMemory(out, sizeof(out));
    DWORD ret = 0;
    BOOL ok = DeviceIoControl(h, IOCTL_STORAGE_PREDICT_FAILURE, NULL, 0, out, (DWORD)sizeof(out), &ret, NULL);
    CloseHandle(h);
    if (!ok || ret < sizeof(uint32_t)) return 0;
    if (out_predict) *out_predict = *(uint32_t *)out;
    return 1;
}

int inspector_storage_physical_nvme_health(int device, uint8_t *buf, uint32_t cap) {
    if (!buf || cap < 512) return 0;
    HANDLE h = open_physical(device);
    if (h == INVALID_HANDLE_VALUE) return 0;

    const size_t additional_offset = offsetof(STORAGE_PROPERTY_QUERY, AdditionalParameters);
    uint8_t inbuf[offsetof(STORAGE_PROPERTY_QUERY, AdditionalParameters) + sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA)];
    ZeroMemory(inbuf, sizeof(inbuf));

    STORAGE_PROPERTY_QUERY q;
    ZeroMemory(&q, sizeof(q));
    q.PropertyId = StorageDeviceProtocolSpecificProperty;
    q.QueryType = PropertyStandardQuery;
    memcpy(inbuf, &q, additional_offset);

    STORAGE_PROTOCOL_SPECIFIC_DATA d;
    ZeroMemory(&d, sizeof(d));
    d.ProtocolType = ProtocolTypeNvme;
    d.DataType = NVMeDataTypeLogPage;
    d.ProtocolDataRequestValue = 0x02; /* NVMe SMART / Health Information log page */
    d.ProtocolDataRequestSubValue = 0;
    d.ProtocolDataOffset = (ULONG)sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
    d.ProtocolDataLength = 512;
    memcpy(inbuf + additional_offset, &d, sizeof(d));

    uint8_t out[sizeof(STORAGE_PROTOCOL_DATA_DESCRIPTOR) + 512 + 64];
    ZeroMemory(out, sizeof(out));
    DWORD ret = 0;
    BOOL ok = DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, inbuf, (DWORD)sizeof(inbuf), out, (DWORD)sizeof(out), &ret, NULL);
    CloseHandle(h);
    if (!ok) return 0;

    STORAGE_PROTOCOL_DATA_DESCRIPTOR *desc = (STORAGE_PROTOCOL_DATA_DESCRIPTOR *)out;
    if (desc->ProtocolSpecificData.ProtocolDataLength < 512) return 0;
    uintptr_t base = (uintptr_t)&desc->ProtocolSpecificData + (uintptr_t)desc->ProtocolSpecificData.ProtocolDataOffset;
    uintptr_t limit = (uintptr_t)out + (uintptr_t)ret;
    if (base + 512 > limit || base < (uintptr_t)out) return 0;
    memcpy(buf, (const void *)base, 512);
    return 1;
}
