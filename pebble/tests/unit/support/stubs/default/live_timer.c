/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/timeline/live_timer.h>

bool PBL_WEAK live_timer_is_finish_reminder(const TimelineItem *item) {
  return false;
}

uint32_t PBL_WEAK live_timer_get_snooze_s(const TimelineItem *reminder) {
  return 0;
}

uint32_t PBL_WEAK live_timer_get_duration_s(const TimelineItem *reminder) {
  return 0;
}

status_t PBL_WEAK live_timer_service_restart_from_reminder(const TimelineItem *reminder,
                                                           uint32_t duration_s) {
  return E_DOES_NOT_EXIST;
}

status_t PBL_WEAK live_timer_service_cancel_from_reminder(const TimelineItem *reminder) {
  return E_DOES_NOT_EXIST;
}

void PBL_WEAK live_timer_service_handle_reminder_triggered(const TimelineItemId *reminder_id) {
}
