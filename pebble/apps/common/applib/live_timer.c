/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/live_timer.h>
#include <pebble/syscalls.h>

status_t live_timer_start(uint32_t key, const char *title, LiveTimerMode mode, uint32_t duration_s,
                          const LiveTimerStyle *style) {
  if (!title) {
    return E_INVALID_ARGUMENT;
  }
  return sys_live_timer_start(key, title, mode, duration_s, style);
}

status_t live_timer_set_style(uint32_t key, const LiveTimerStyle *style) {
  return sys_live_timer_set_style(key, style);
}

status_t live_timer_cancel(uint32_t key) {
  return sys_live_timer_cancel(key);
}

int32_t live_timer_get_seconds(uint32_t key) {
  return sys_live_timer_get_seconds(key);
}
