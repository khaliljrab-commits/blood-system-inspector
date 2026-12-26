#ifndef INSPECTOR_SHELL_WIN_H
#define INSPECTOR_SHELL_WIN_H

#include <stdint.h>

/* Minimal Windows shell helpers: tray icon and menu, balloon notifications,
   clipboard text, opening folders, filename stamps, single-instance guard,
   append-only logging, work-area sizing, window icon, and startup registration. */

int inspector_notify(const char *title_utf8, const char *body_utf8, int severity);
void inspector_notify_shutdown(void);
int inspector_clipboard_set(const char *text_utf8);
int inspector_open_folder(const char *path_utf8);
int inspector_local_stamp(char *out_utf8, uint32_t cap);
int inspector_single_instance(void);
int inspector_append_text(const char *path_utf8, const char *text_utf8);
int inspector_work_area(uint32_t *out_w, uint32_t *out_h);
void inspector_apply_icon(void);
int inspector_tray_init(void);
int inspector_tray_exit_requested(void);
int inspector_tray_tip(const char *text_utf8);
int inspector_tray_snooze_minutes(void);
void inspector_hide_window(void);
int inspector_startup_enabled(void);
int inspector_set_startup(int enable);
int inspector_started_minimized(void);
int inspector_high_contrast_active(void);
int inspector_set_mini_mode(int enable);
int inspector_mini_mode_active(void);
int inspector_tray_mini_requested(void);

#endif


