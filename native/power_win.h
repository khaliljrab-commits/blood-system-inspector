#ifndef INSPECTOR_POWER_WIN_H
#define INSPECTOR_POWER_WIN_H

#include <stdint.h>

/* Minimal C ABI over GetSystemPowerStatus and battery device IOCTLs. */

int inspector_power_refresh(void);
int inspector_power_ac_status(void);
int inspector_power_battery_flag(void);
int inspector_power_battery_percent(void);
int inspector_power_battery_seconds(void);
int inspector_power_has_battery(void);
int inspector_battery_has_info(void);
int inspector_battery_has_status(void);
uint32_t inspector_battery_design_mwh(void);
uint32_t inspector_battery_full_mwh(void);
uint32_t inspector_battery_current_mwh(void);
int32_t inspector_battery_rate_mw(void);
uint32_t inspector_battery_voltage_mv(void);
uint32_t inspector_battery_cycle_count(void);

#endif
