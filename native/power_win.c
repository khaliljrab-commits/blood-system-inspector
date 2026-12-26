// Minimal Windows power/battery FFI shim for Blood System Inspector.
// GetSystemPowerStatus supplies charge/AC state; SetupDi + battery IOCTLs
// supply design/full capacity, cycle count, voltage, and power rate when present.

#include <windows.h>
#include <initguid.h>
#include <devguid.h>
#include <setupapi.h>
#include <batclass.h>
#include <winioctl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "power_win.h"

typedef struct {
    int valid;
    int ac_status;
    int battery_flag;
    int battery_percent;
    int battery_seconds;
    int has_battery;
    int has_info;
    int has_status;
    uint32_t design_mwh;
    uint32_t full_mwh;
    uint32_t current_mwh;
    int32_t rate_mw;
    uint32_t voltage_mv;
    uint32_t cycle_count;
} PowerCache;

static PowerCache g_power;
static SRWLOCK g_power_lock = SRWLOCK_INIT;

static void query_battery_ioctl(void) {
    HDEVINFO hdev = SetupDiGetClassDevs(&GUID_DEVCLASS_BATTERY, 0, 0, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (hdev == INVALID_HANDLE_VALUE) return;
    for (DWORD i = 0; i < 8; i++) {
        SP_DEVICE_INTERFACE_DATA did;
        ZeroMemory(&did, sizeof(did));
        did.cbSize = sizeof(did);
        if (!SetupDiEnumDeviceInterfaces(hdev, NULL, &GUID_DEVCLASS_BATTERY, i, &did)) break;
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailA(hdev, &did, NULL, 0, &needed, NULL);
        if (needed == 0) continue;
        SP_DEVICE_INTERFACE_DETAIL_DATA_A *detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_A *)malloc(needed);
        if (!detail) continue;
        ZeroMemory(detail, needed);
        detail->cbSize = (DWORD)sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
        if (!SetupDiGetDeviceInterfaceDetailA(hdev, &did, detail, needed, NULL, NULL)) {
            free(detail);
            continue;
        }
        HANDLE hbat = CreateFileA(detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, NULL);
        free(detail);
        if (hbat == INVALID_HANDLE_VALUE) continue;

        ULONG tag = 0;
        ULONG wait = 0;
        DWORD bytes = 0;
        if (DeviceIoControl(hbat, IOCTL_BATTERY_QUERY_TAG, &wait, sizeof(wait), &tag, sizeof(tag), &bytes, NULL) && tag != 0) {
            BATTERY_QUERY_INFORMATION bqi;
            ZeroMemory(&bqi, sizeof(bqi));
            bqi.BatteryTag = tag;
            bqi.InformationLevel = BatteryInformation;
            BATTERY_INFORMATION bi;
            ZeroMemory(&bi, sizeof(bi));
            if (DeviceIoControl(hbat, IOCTL_BATTERY_QUERY_INFORMATION, &bqi, sizeof(bqi), &bi, sizeof(bi), &bytes, NULL)) {
                g_power.has_battery = 1;
                g_power.has_info = 1;
                g_power.design_mwh = (uint32_t)bi.DesignedCapacity;
                g_power.full_mwh = (uint32_t)bi.FullChargedCapacity;
                g_power.cycle_count = (uint32_t)bi.CycleCount;
            }
            BATTERY_WAIT_STATUS bws;
            ZeroMemory(&bws, sizeof(bws));
            bws.BatteryTag = tag;
            BATTERY_STATUS bs;
            ZeroMemory(&bs, sizeof(bs));
            if (DeviceIoControl(hbat, IOCTL_BATTERY_QUERY_STATUS, &bws, sizeof(bws), &bs, sizeof(bs), &bytes, NULL)) {
                g_power.has_battery = 1;
                g_power.has_status = 1;
                g_power.current_mwh = (uint32_t)bs.Capacity;
                g_power.rate_mw = (int32_t)bs.Rate;
                g_power.voltage_mv = (uint32_t)bs.Voltage;
            }
        }
        CloseHandle(hbat);
        if (g_power.has_battery) break;
    }
    SetupDiDestroyDeviceInfoList(hdev);
}

int inspector_power_refresh(void) {
    AcquireSRWLockExclusive(&g_power_lock);
    ZeroMemory(&g_power, sizeof(g_power));
    g_power.ac_status = 255;
    g_power.battery_flag = 255;
    g_power.battery_percent = -1;
    g_power.battery_seconds = -1;

    SYSTEM_POWER_STATUS sps;
    ZeroMemory(&sps, sizeof(sps));
    if (GetSystemPowerStatus(&sps)) {
        g_power.valid = 1;
        g_power.ac_status = (int)sps.ACLineStatus;
        g_power.battery_flag = (int)sps.BatteryFlag;
        if (sps.BatteryLifePercent != 255) g_power.battery_percent = (int)sps.BatteryLifePercent;
        if (sps.BatteryLifeTime != (DWORD)-1) g_power.battery_seconds = (int)sps.BatteryLifeTime;
        if (sps.BatteryFlag != 255 && (sps.BatteryFlag & 128) == 0) g_power.has_battery = 1;
    }
    query_battery_ioctl();
    if (g_power.has_battery) g_power.valid = 1;
    int valid = g_power.valid;
    ReleaseSRWLockExclusive(&g_power_lock);
    return valid;
}

int inspector_power_ac_status(void) {
    AcquireSRWLockShared(&g_power_lock);
    int v = g_power.ac_status;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

int inspector_power_battery_flag(void) {
    AcquireSRWLockShared(&g_power_lock);
    int v = g_power.battery_flag;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

int inspector_power_battery_percent(void) {
    AcquireSRWLockShared(&g_power_lock);
    int v = g_power.battery_percent;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

int inspector_power_battery_seconds(void) {
    AcquireSRWLockShared(&g_power_lock);
    int v = g_power.battery_seconds;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

int inspector_power_has_battery(void) {
    AcquireSRWLockShared(&g_power_lock);
    int v = g_power.has_battery;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

int inspector_battery_has_info(void) {
    AcquireSRWLockShared(&g_power_lock);
    int v = g_power.has_info;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

int inspector_battery_has_status(void) {
    AcquireSRWLockShared(&g_power_lock);
    int v = g_power.has_status;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

uint32_t inspector_battery_design_mwh(void) {
    AcquireSRWLockShared(&g_power_lock);
    uint32_t v = g_power.design_mwh;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

uint32_t inspector_battery_full_mwh(void) {
    AcquireSRWLockShared(&g_power_lock);
    uint32_t v = g_power.full_mwh;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

uint32_t inspector_battery_current_mwh(void) {
    AcquireSRWLockShared(&g_power_lock);
    uint32_t v = g_power.current_mwh;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

int32_t inspector_battery_rate_mw(void) {
    AcquireSRWLockShared(&g_power_lock);
    int32_t v = g_power.rate_mw;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

uint32_t inspector_battery_voltage_mv(void) {
    AcquireSRWLockShared(&g_power_lock);
    uint32_t v = g_power.voltage_mv;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}

uint32_t inspector_battery_cycle_count(void) {
    AcquireSRWLockShared(&g_power_lock);
    uint32_t v = g_power.cycle_count;
    ReleaseSRWLockShared(&g_power_lock);
    return v;
}
