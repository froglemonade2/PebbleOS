/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/status.h>

//! @addtogroup Foundation
//! @{
//!   @addtogroup LiveTimer Live Timer
//!   \brief Timers that live on the timeline and pop up when they finish.
//!
//!   A live timer is a timeline pin with a counter that ticks every second. While it runs it
//!   shows in Timeline Peek on the watchface, and a countdown pops up a reminder with a vibration
//!   when it reaches zero, even if the app is no longer running. Each app names its timers with
//!   keys of its choosing, so it can find them again after it is relaunched.
//!
//!   When a countdown finishes, its popup offers Snooze, which runs the same timer again for
//!   LiveTimerStyle::snooze_s, Restart, which runs it again for its full length, Dismiss, which
//!   cancels it, and Open App. A snoozed or restarted timer keeps its key, title and style, so
//!   live_timer_get_seconds() follows it; a dismissed one returns E_DOES_NOT_EXIST.
//!
//!   The style of a timer sets the colors, icon, counter size, text size and finish vibration of
//!   its pin, peek and popup. It can be changed while the timer runs.
//!
//!   @code{.c}
//!   #define TEA_TIMER_KEY 1
//!
//!   LiveTimerStyle style = LIVE_TIMER_STYLE_DEFAULT;
//!   style.background_color = GColorJaegerGreen;
//!   style.digits = LiveTimerDigitsLarge;
//!   style.vibe = LiveTimerVibeDouble;
//!   style.text_size = LiveTimerTextLarge;
//!   strncpy(style.finish_text, "Tea is ready", sizeof(style.finish_text) - 1);
//!   live_timer_start(TEA_TIMER_KEY, "Tea", LiveTimerModeCountdown, 4 * 60, &style);
//!   @endcode
//!   @{

//! Maximum number of live timers an app can have at once.
#define LIVE_TIMER_MAX_PER_APP 4

//! Size of LiveTimerStyle::finish_text, with its terminating NUL.
#define LIVE_TIMER_FINISH_TEXT_SIZE 32

//! Snooze length of a countdown's finish popup when its style leaves LiveTimerStyle::snooze_s at 0.
#define LIVE_TIMER_DEFAULT_SNOOZE_S (5 * 60)

//! Longest countdown or stopwatch, in seconds: 24 hours.
#define LIVE_TIMER_MAX_DURATION_S (24 * 60 * 60)

//! How a live timer counts.
typedef enum {
  //! Counts down to zero, then pops up a reminder.
  LiveTimerModeCountdown = 0,
  //! Counts up from when it started, until cancelled or LIVE_TIMER_MAX_DURATION_S passes.
  LiveTimerModeStopwatch = 1,
} LiveTimerMode;

//! Size of the counter in the timer's card.
typedef enum {
  LiveTimerDigitsSmall = 0,
  LiveTimerDigitsMedium = 1,
  LiveTimerDigitsLarge = 2,
} LiveTimerDigits;

//! Size of the text in Timeline Peek and the finish popup.
typedef enum {
  //! The system's text sizes.
  LiveTimerTextDefault = 0,
  //! A big counter in Timeline Peek, and a big title and timer length in the finish popup.
  LiveTimerTextLarge = 1,
} LiveTimerText;

//! Vibration when a countdown finishes.
typedef enum {
  //! The user's notification vibration.
  LiveTimerVibeDefault = 0,
  LiveTimerVibeShort = 1,
  LiveTimerVibeLong = 2,
  LiveTimerVibeDouble = 3,
  //! Five pulses, hard to miss.
  LiveTimerVibeInsistent = 4,
} LiveTimerVibe;

//! Look of a live timer's pin, peek and finish popup.
typedef struct {
  //! Background of the card and popup; GColorClear for the system default.
  GColor background_color;
  //! Text color; GColorClear for the system default.
  GColor text_color;
  //! Accent color, used by the pin in the timeline list; GColorClear for the system default.
  GColor accent_color;
  //! Published resource id of the icon, as for app glances; 0 for the system timer icon.
  uint32_t icon;
  //! Size of the counter in the card.
  LiveTimerDigits digits;
  //! Vibration when a countdown finishes.
  LiveTimerVibe vibe;
  //! true to keep the timer out of Timeline Peek on the watchface.
  bool hide_from_peek;
  //! Size of the text in Timeline Peek and the finish popup.
  LiveTimerText text_size;
  //! Line under the title in a countdown's finish popup, such as "Alarm" or "Time to stretch".
  //! An empty string, as in LIVE_TIMER_STYLE_DEFAULT, shows "Timer done" in the watch's language.
  char finish_text[LIVE_TIMER_FINISH_TEXT_SIZE];
  //! Length of the Snooze action of a countdown's finish popup, in seconds, at most
  //! LIVE_TIMER_MAX_DURATION_S; 0 for LIVE_TIMER_DEFAULT_SNOOZE_S.
  uint32_t snooze_s;
} LiveTimerStyle;

//! System default style.
#define LIVE_TIMER_STYLE_DEFAULT                    \
  ((LiveTimerStyle){                                \
    .background_color = {.argb = GColorClearARGB8}, \
    .text_color = {.argb = GColorClearARGB8},       \
    .accent_color = {.argb = GColorClearARGB8},     \
    .icon = 0,                                      \
    .digits = LiveTimerDigitsMedium,                \
    .vibe = LiveTimerVibeDefault,                   \
    .hide_from_peek = false,                        \
    .text_size = LiveTimerTextDefault,              \
    .finish_text = "",                              \
    .snooze_s = 0,                                  \
  })

//! Start a live timer, or restart the app's timer with the same key.
//! @param key App-chosen key of the timer.
//! @param title Title of the pin and popup, at most 50 bytes are kept.
//! @param mode Whether to count down or up.
//! @param duration_s Length of a countdown, in seconds, from 1 to LIVE_TIMER_MAX_DURATION_S.
//!   Ignored by a stopwatch.
//! @param style Look of the timer, or NULL for LIVE_TIMER_STYLE_DEFAULT.
//! @return S_SUCCESS, E_INVALID_ARGUMENT for a bad title, mode, duration or style,
//!   E_OUT_OF_RESOURCES if the app already has LIVE_TIMER_MAX_PER_APP other timers,
//!   or E_INTERNAL if the timeline could not store it.
status_t live_timer_start(uint32_t key, const char *title, LiveTimerMode mode, uint32_t duration_s,
                          const LiveTimerStyle *style);

//! Change the look of a running live timer, keeping its time.
//! @param key Key of the timer.
//! @param style New look, or NULL for LIVE_TIMER_STYLE_DEFAULT.
//! @return S_SUCCESS, E_DOES_NOT_EXIST if the app has no running timer with this key,
//!   E_INVALID_ARGUMENT for a bad style, or E_INTERNAL.
status_t live_timer_set_style(uint32_t key, const LiveTimerStyle *style);

//! Stop a live timer and remove it from the timeline.
//! @param key Key of the timer.
//! @return S_SUCCESS, or E_DOES_NOT_EXIST if the app has no timer with this key.
status_t live_timer_cancel(uint32_t key);

//! Read a running live timer.
//! @param key Key of the timer.
//! @return Seconds left on a countdown or elapsed on a stopwatch, or E_DOES_NOT_EXIST if the app
//!   has no running timer with this key.
int32_t live_timer_get_seconds(uint32_t key);

//!   @} // end addtogroup LiveTimer
//! @} // end addtogroup Foundation
