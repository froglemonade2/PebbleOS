/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "attribute.h"
#include "item.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include <pbl/util/uuid.h>

#include <pebble/applib/live_timer.h>
#include <pebble/applib/status.h>

/**
 * @defgroup services_timeline_live_timer Live timers
 * @ingroup services_timeline
 * @brief Timeline pins with a ticking counter, started by watch apps.
 *
 * A live timer is a pin with LayoutIdLiveTimer whose parent is the app that started it. Its id is
 * derived from the app's UUID and a key the app picks, so the app finds it again after a relaunch
 * without the watch keeping any other state. The pin starts when the timer starts and lasts for
 * the countdown, rounded up to the minute, or LIVE_TIMER_MAX_DURATION_S for a stopwatch. It is
 * persistent, so it stays in Timeline Peek while it runs, unless its style hides it there.
 *
 * A countdown also gets a reminder at the moment it reaches zero, a child of the pin, which pops
 * up with the finish vibration of the style. Removing the pin removes the reminder.
 *
 * The style lives in the attributes: AttributeIdBgColor, AttributeIdPrimaryColor,
 * AttributeIdSecondaryColor, the icon attributes, AttributeIdLiveTimerDigits and, on the
 * reminder, AttributeIdVibrationPattern.
 * @{
 */

/**
 * @brief Id of the pin of a live timer.
 *
 * @param app_id UUID of the app that owns the timer.
 * @param key Key the app gave the timer.
 * @param[out] id_out Pin id.
 */
void live_timer_get_pin_id(const Uuid *app_id, uint32_t key, TimelineItemId *id_out);

/**
 * @brief Id of the reminder popped up when a countdown finishes.
 *
 * @param app_id UUID of the app that owns the timer.
 * @param key Key the app gave the timer.
 * @param[out] id_out Reminder id.
 */
void live_timer_get_reminder_id(const Uuid *app_id, uint32_t key, TimelineItemId *id_out);

/**
 * @brief Check a style.
 *
 * @param style Style to check.
 * @return true if its counter size and vibration are known values.
 */
bool live_timer_style_is_valid(const LiveTimerStyle *style);

/**
 * @brief Add the attributes describing a live timer to a list.
 *
 * @param list List to add to.
 * @param title Title of the timer.
 * @param mode Mode of the timer.
 * @param end_time Time a countdown reaches zero; unused by a stopwatch.
 * @param style Style of the timer.
 */
void live_timer_add_attributes(AttributeList *list, const char *title, LiveTimerMode mode,
                               time_t end_time, const LiveTimerStyle *style);

/**
 * @brief Seconds shown by a live timer's counter.
 *
 * @param mode Mode of the timer.
 * @param start_time Time the timer started.
 * @param end_time Time a countdown reaches zero.
 * @param now Current time.
 * @return Seconds left on a countdown, at least 0, or elapsed on a stopwatch, at most
 *         LIVE_TIMER_MAX_DURATION_S.
 */
static inline uint32_t live_timer_get_counter_seconds(LiveTimerMode mode, time_t start_time,
                                                      time_t end_time, time_t now) {
  const time_t seconds = (mode == LiveTimerModeCountdown) ? (end_time - now) : (now - start_time);
  if (seconds <= 0) {
    return 0;
  }
  return (seconds > LIVE_TIMER_MAX_DURATION_S) ? LIVE_TIMER_MAX_DURATION_S : (uint32_t)seconds;
}

/** Buffer size that fits any counter from live_timer_format_counter(), such as "24:00:00". */
#define LIVE_TIMER_COUNTER_BUFFER_LENGTH (12)

/**
 * @brief Format a counter as "M:SS", or "H:MM:SS" from an hour on.
 *
 * @param seconds Value of the counter.
 * @param[out] buffer Buffer for the text.
 * @param buffer_size Size of @p buffer.
 */
static inline void live_timer_format_counter(uint32_t seconds, char *buffer, size_t buffer_size) {
  const unsigned int h = seconds / 3600;
  const unsigned int m = (seconds / 60) % 60;
  const unsigned int s = seconds % 60;
  if (h > 0) {
    snprintf(buffer, buffer_size, "%u:%02u:%02u", h, m, s);
  } else {
    snprintf(buffer, buffer_size, "%u:%02u", m, s);
  }
}

/**
 * @brief Start a live timer, replacing the app's timer with the same key.
 *
 * @param app_id UUID of the app that owns the timer.
 * @param key Key the app gave the timer.
 * @param title Title of the timer.
 * @param mode Mode of the timer.
 * @param duration_s Length of a countdown, in seconds; unused by a stopwatch.
 * @param style Style of the timer, or NULL for LIVE_TIMER_STYLE_DEFAULT.
 * @return A status_t, see live_timer_start().
 */
status_t live_timer_service_start(const Uuid *app_id, uint32_t key, const char *title,
                                  LiveTimerMode mode, uint32_t duration_s,
                                  const LiveTimerStyle *style);

/**
 * @brief Restyle a running live timer.
 *
 * @param app_id UUID of the app that owns the timer.
 * @param key Key the app gave the timer.
 * @param style New style, or NULL for LIVE_TIMER_STYLE_DEFAULT.
 * @return A status_t, see live_timer_set_style().
 */
status_t live_timer_service_set_style(const Uuid *app_id, uint32_t key,
                                      const LiveTimerStyle *style);

/**
 * @brief Remove a live timer and its reminder.
 *
 * @param app_id UUID of the app that owns the timer.
 * @param key Key the app gave the timer.
 * @return S_SUCCESS, or E_DOES_NOT_EXIST.
 */
status_t live_timer_service_cancel(const Uuid *app_id, uint32_t key);

/**
 * @brief Read a running live timer.
 *
 * @param app_id UUID of the app that owns the timer.
 * @param key Key the app gave the timer.
 * @return Value of its counter, or E_DOES_NOT_EXIST if it is not running.
 */
int32_t live_timer_service_get_seconds(const Uuid *app_id, uint32_t key);

/**
 * @brief Whether an item is the finish reminder of a live timer.
 *
 * @param item Item.
 * @return true for the reminder of a countdown live timer.
 */
bool live_timer_is_finish_reminder(const TimelineItem *item);

/**
 * @brief Snooze length of a live timer's finish reminder.
 *
 * @param reminder Finish reminder of a live timer.
 * @return Seconds.
 */
uint32_t live_timer_get_snooze_s(const TimelineItem *reminder);

/**
 * @brief Full length of a live timer's countdown, from its finish reminder.
 *
 * @param reminder Finish reminder of a live timer.
 * @return Seconds, or 0 if unknown.
 */
uint32_t live_timer_get_duration_s(const TimelineItem *reminder);

/**
 * @brief Run a finished live timer again for a while, from its finish reminder.
 *
 * The timer keeps its app, key, title and style, so its app finds it as before. Used by the
 * finish popup's Snooze and Restart.
 *
 * @param reminder Finish reminder of a live timer.
 * @param duration_s Length of the new countdown.
 * @return S_SUCCESS, E_DOES_NOT_EXIST if the timer is gone, or an error of
 *   live_timer_service_start().
 */
status_t live_timer_service_restart_from_reminder(const TimelineItem *reminder,
                                                  uint32_t duration_s);

/**
 * @brief Cancel a finished live timer from its finish reminder, as the popup's Dismiss does.
 *
 * @param reminder Finish reminder of a live timer.
 * @return S_SUCCESS or E_DOES_NOT_EXIST.
 */
status_t live_timer_service_cancel_from_reminder(const TimelineItem *reminder);

/**
 * @brief Take a finished countdown out of Timeline Peek when its reminder pops up.
 *
 * The pin lasts whole minutes, so without this a countdown would keep peeking for up to a minute
 * after it reaches zero. The pin stays in the timeline, dismissed. Does nothing for reminders of
 * other items.
 *
 * @param reminder_id Id of the reminder that is being shown.
 */
void live_timer_service_handle_reminder_triggered(const TimelineItemId *reminder_id);

/** @} */
