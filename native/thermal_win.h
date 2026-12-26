#ifndef INSPECTOR_THERMAL_WIN_H
#define INSPECTOR_THERMAL_WIN_H

/* Minimal C ABI over the Windows ACPI thermal-zone PDH counter. */

int inspector_thermal_read(double *out_celsius);

#endif
