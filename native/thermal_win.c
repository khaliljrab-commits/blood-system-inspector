// Minimal Windows ACPI thermal-zone FFI shim for Blood System Inspector.
// Reads the "Thermal Zone Information" PDH counter set, which standard user
// processes can query on most systems without a kernel driver. This is a
// best-effort ACPI zone reading (for example \_TZ.THRM), not a direct CPU die
// temperature sensor; when no zone is exposed the read fails and callers show
// "Unavailable" rather than inventing a value.

#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <stdlib.h>

#include "thermal_win.h"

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

// High Precision Temperature is reported in tenths of Kelvin; the fallback
// Temperature counter is reported in whole Kelvin.
static int read_counter_celsius(const WCHAR *path, int tenths_of_kelvin, double *out_celsius) {
    PDH_HQUERY query = NULL;
    PDH_HCOUNTER counter = NULL;
    if (PdhOpenQueryW(NULL, 0, &query) != ERROR_SUCCESS) return 0;
    if (PdhAddEnglishCounterW(query, path, 0, &counter) != ERROR_SUCCESS) {
        PdhCloseQuery(query);
        return 0;
    }
    if (PdhCollectQueryData(query) != ERROR_SUCCESS) {
        PdhCloseQuery(query);
        return 0;
    }
    Sleep(50);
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
    int ok = 0;
    double celsius = 0.0;
    double low = tenths_of_kelvin ? 2000.0 : 200.0;
    double high = tenths_of_kelvin ? 5000.0 : 500.0;
    for (DWORD i = 0; i < count && !ok; i++) {
        PDH_FMT_COUNTERVALUE *v = &items[i].FmtValue;
        if (v->CStatus != PDH_CSTATUS_VALID_DATA && v->CStatus != PDH_CSTATUS_NEW_DATA) continue;
        double raw = v->doubleValue;
        if (!(raw >= low && raw <= high)) continue;
        double kelvin = tenths_of_kelvin ? raw / 10.0 : raw;
        double value = kelvin - 273.15;
        if (value > -40.0 && value < 200.0) {
            celsius = value;
            ok = 1;
        }
    }
    free(items);
    PdhCloseQuery(query);
    if (ok) *out_celsius = celsius;
    return ok;
}

int inspector_thermal_read(double *out_celsius) {
    if (!out_celsius) return 0;
    double celsius = 0.0;
    if (read_counter_celsius(L"\\Thermal Zone Information(*)\\High Precision Temperature", 1, &celsius)) {
        *out_celsius = celsius;
        return 1;
    }
    if (read_counter_celsius(L"\\Thermal Zone Information(*)\\Temperature", 0, &celsius)) {
        *out_celsius = celsius;
        return 1;
    }
    return 0;
}
