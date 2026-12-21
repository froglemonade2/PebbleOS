/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/settings/settings.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/blob_db/reminder_db.h>
#include <pebble/services/timeline/event.h>
#include <pebble/services/timeline/live_timer.h>
#include <pebble/services/timeline/reminders.h>
#include <pebble/services/timeline/timeline.h>
#include <pebble/syscalls.h>
#include <resource/timeline_resource_ids.auto.h>

PBL_LOG_MODULE_DECLARE(service_timeline, CONFIG_SERVICE_TIMELINE_LOG_LEVEL);

// Marks XORed into the app UUID, so timer ids never collide with the app's own id
#define PIN_ID_MARK      0x4C54 // "LT"
#define REMINDER_ID_MARK 0x5254 // "RT"

static void prv_derive_id(const Uuid *app_id, uint32_t key, uint16_t mark, TimelineItemId *id_out) {
  *id_out = *app_id;
  uint8_t *bytes = (uint8_t *)id_out;
  bytes[0] ^= (uint8_t)(mark >> 8);
  bytes[1] ^= (uint8_t)mark;
  bytes[12] ^= (uint8_t)(key >> 24);
  bytes[13] ^= (uint8_t)(key >> 16);
  bytes[14] ^= (uint8_t)(key >> 8);
  bytes[15] ^= (uint8_t)key;
}

void live_timer_get_pin_id(const Uuid *app_id, uint32_t key, TimelineItemId *id_out) {
  prv_derive_id(app_id, key, PIN_ID_MARK, id_out);
}

void live_timer_get_reminder_id(const Uuid *app_id, uint32_t key, TimelineItemId *id_out) {
  prv_derive_id(app_id, key, REMINDER_ID_MARK, id_out);
}

bool live_timer_style_is_valid(const LiveTimerStyle *style) {
  return ((style->digits <= LiveTimerDigitsLarge) && (style->vibe <= LiveTimerVibeInsistent) &&
          (style->text_size <= LiveTimerTextLarge) &&
          (style->snooze_s <= LIVE_TIMER_MAX_DURATION_S) &&
          memchr(style->finish_text, '\0', sizeof(style->finish_text)));
}

static void prv_add_color(AttributeList *list, AttributeId id, GColor color) {
  if (color.argb != GColorClearARGB8) {
    attribute_list_add_uint8(list, id, color.argb);
  }
}

void live_timer_add_attributes(AttributeList *list, const char *title, LiveTimerMode mode,
                               time_t end_time, const LiveTimerStyle *style) {
  attribute_list_add_cstring(list, AttributeIdTitle, title);
  attribute_list_add_uint8(list, AttributeIdLiveTimerMode, mode);
  if (mode == LiveTimerModeCountdown) {
    attribute_list_add_time(list, AttributeIdLiveTimerEnd, end_time);
  }
  attribute_list_add_uint8(list, AttributeIdLiveTimerDigits, style->digits);
  if (style->text_size != LiveTimerTextDefault) {
    attribute_list_add_uint8(list, AttributeIdLiveTimerText, style->text_size);
  }
  prv_add_color(list, AttributeIdBgColor, style->background_color);
  prv_add_color(list, AttributeIdPrimaryColor, style->text_color);
  prv_add_color(list, AttributeIdSecondaryColor, style->accent_color);
  const uint32_t icon = style->icon ?: TIMELINE_RESOURCE_ALARM_CLOCK;
  attribute_list_add_resource_id(list, AttributeIdIconTiny, icon);
  attribute_list_add_resource_id(list, AttributeIdIconPin, icon);
  attribute_list_add_resource_id(list, AttributeIdIconSmall, icon);
  attribute_list_add_resource_id(list, AttributeIdIconLarge, icon);
}

static void prv_get_vibe_pattern(LiveTimerVibe vibe, Uint32List **pattern_out) {
  // Laid out like a Uint32List
  static const struct {
    uint16_t num_values;
    uint32_t values[9];
  } s_patterns[] = {
    [LiveTimerVibeShort] = {1, {150}},
    [LiveTimerVibeLong] = {1, {1000}},
    [LiveTimerVibeDouble] = {3, {200, 150, 200}},
    [LiveTimerVibeInsistent] = {9, {400, 200, 400, 200, 400, 200, 400, 200, 400}},
  };
  *pattern_out = (vibe == LiveTimerVibeDefault) ? nullptr : (Uint32List *)&s_patterns[vibe];
}

////////////////////////////
// Storage
////////////////////////////

typedef struct {
  const Uuid *app_id;
  const TimelineItemId *except_id;
  time_t now;
  unsigned int count;
} CountContext;

static bool prv_count_running(struct pbl_settings_file *file, struct pbl_settings_record *info,
                              void *data) {
  CountContext *ctx = data;
  if ((info->key_len != UUID_SIZE) || (info->val_len < (int)sizeof(SerializedTimelineItemHeader))) {
    return true;
  }
  SerializedTimelineItemHeader header;
  pbl_settings_read_val(file, &header, sizeof(header));
  if ((header.common.layout != LayoutIdLiveTimer) ||
      !uuid_equal(&header.common.parent_id, ctx->app_id)) {
    return true;
  }
  const time_t end = header.common.timestamp + (header.common.duration * PBL_SEC_PER_MIN);
  if (ctx->now >= end) {
    return true;
  }
  TimelineItemId id;
  pbl_settings_read_key(file, &id, sizeof(id));
  if (!uuid_equal(&id, ctx->except_id)) {
    ctx->count++;
  }
  return true;
}

static unsigned int prv_count_other_running(const Uuid *app_id, const TimelineItemId *except_id,
                                            time_t now) {
  CountContext ctx = {.app_id = app_id, .except_id = except_id, .now = now};
  pin_db_each(prv_count_running, &ctx);
  return ctx.count;
}

typedef struct {
  const Uuid *app_id;
  uint32_t key;
  const char *title;
  LiveTimerMode mode;
  time_t start_time;
  time_t end_time;
  const LiveTimerStyle *style;
  bool add_reminder;
  //! Full length of the countdown, kept through snoozes for Restart; 0 for end - start
  uint32_t full_duration_s;
} TimerSpec;

static uint16_t prv_pin_duration_m(const TimerSpec *spec) {
  const time_t end = (spec->mode == LiveTimerModeCountdown)
                         ? spec->end_time
                         : (spec->start_time + LIVE_TIMER_MAX_DURATION_S);
  const time_t length_s = PBL_MAX(end - spec->start_time, 1);
  return (uint16_t)((length_s + PBL_SEC_PER_MIN - 1) / PBL_SEC_PER_MIN);
}

static status_t prv_write_timer(const TimerSpec *spec) {
  AttributeList attr_list = {};
  live_timer_add_attributes(&attr_list, spec->title, spec->mode, spec->end_time, spec->style);

  AttributeList stop_attrs = {};
  attribute_list_add_cstring(&stop_attrs, AttributeIdTitle, pbl_i18n_get("Stop", &attr_list));
  AttributeList open_attrs = {};
  attribute_list_add_cstring(&open_attrs, AttributeIdTitle, pbl_i18n_get("Open App", &attr_list));
  attribute_list_add_uint32(&open_attrs, AttributeIdLaunchCode, spec->key);
  TimelineItemActionGroup action_group = {
    .num_actions = 2,
    .actions = (TimelineItemAction[]){
      {.id = 0, .type = TimelineItemActionTypeOpenWatchApp, .attr_list = open_attrs},
      {.id = 1, .type = TimelineItemActionTypeRemove, .attr_list = stop_attrs},
    },
  };

  status_t rv = S_SUCCESS;
  TimelineItem *item = timeline_item_create_with_attributes(
      spec->start_time, prv_pin_duration_m(spec), TimelineItemTypePin, LayoutIdLiveTimer,
      &attr_list, &action_group);
  if (!item) {
    rv = E_INTERNAL;
    goto cleanup;
  }
  live_timer_get_pin_id(spec->app_id, spec->key, &item->header.id);
  item->header.parent_id = *spec->app_id;
  item->header.from_watch = true;
  item->header.persistent = !spec->style->hide_from_peek;
  item->header.dismissed = spec->style->hide_from_peek;
  if (!timeline_add(item)) {
    rv = E_INTERNAL;
    goto cleanup;
  }

  if (spec->add_reminder) {
    // The popup: the pin's attributes and the open action, plus the finish vibration
    Uint32List *vibe_pattern;
    prv_get_vibe_pattern(spec->style->vibe, &vibe_pattern);
    if (vibe_pattern) {
      attribute_list_add_uint32_list(&attr_list, AttributeIdVibrationPattern, vibe_pattern);
    }
    // The reminder card shows its body under the title
    const char *finish_text = (spec->style->finish_text[0] != '\0')
                                  ? spec->style->finish_text
                                  : pbl_i18n_get("Timer done", &attr_list);
    attribute_list_add_cstring(&attr_list, AttributeIdBody, finish_text);
    attribute_list_add_uint32(
        &attr_list, AttributeIdLiveTimerDuration,
        spec->full_duration_s ?: (uint32_t)(spec->end_time - spec->start_time));
    // Enough of the style to run the timer again from the popup
    attribute_list_add_uint8(&attr_list, AttributeIdLiveTimerVibe, spec->style->vibe);
    attribute_list_add_uint32(&attr_list, AttributeIdLiveTimerSnooze,
                              spec->style->snooze_s ?: LIVE_TIMER_DEFAULT_SNOOZE_S);
    TimelineItemActionGroup reminder_actions = {
      .num_actions = 1,
      .actions = (TimelineItemAction[]){
        {.id = 0, .type = TimelineItemActionTypeOpenWatchApp, .attr_list = open_attrs},
      },
    };
    TimelineItem *reminder =
        timeline_item_create_with_attributes(spec->end_time, 0, TimelineItemTypeReminder,
                                             LayoutIdReminder, &attr_list, &reminder_actions);
    if (!reminder) {
      rv = E_INTERNAL;
      goto cleanup;
    }
    live_timer_get_reminder_id(spec->app_id, spec->key, &reminder->header.id);
    reminder->header.parent_id = item->header.id;
    reminder->header.from_watch = true;
    if (reminders_insert(reminder) != 0) {
      rv = E_INTERNAL;
    }
    timeline_item_destroy(reminder);
  }

cleanup:
  if ((rv != S_SUCCESS) && item) {
    timeline_remove(&item->header.id);
  }
  timeline_item_destroy(item);
  pbl_i18n_free_all(&attr_list);
  attribute_list_destroy_list(&attr_list);
  attribute_list_destroy_list(&stop_attrs);
  attribute_list_destroy_list(&open_attrs);
  return rv;
}

////////////////////////////
// API
////////////////////////////

static bool prv_title_is_valid(const char *title) {
  return (title && (title[0] != '\0'));
}

static status_t prv_start(const Uuid *app_id, uint32_t key, const char *title, LiveTimerMode mode,
                          uint32_t duration_s, const LiveTimerStyle *style,
                          uint32_t full_duration_s) {
  const LiveTimerStyle default_style = LIVE_TIMER_STYLE_DEFAULT;
  style = style ?: &default_style;
  if (!prv_title_is_valid(title) || !live_timer_style_is_valid(style) ||
      ((mode != LiveTimerModeCountdown) && (mode != LiveTimerModeStopwatch)) ||
      ((mode == LiveTimerModeCountdown) &&
       ((duration_s == 0) || (duration_s > LIVE_TIMER_MAX_DURATION_S)))) {
    return E_INVALID_ARGUMENT;
  }

  const time_t now = pbl_realtime();
  TimelineItemId pin_id;
  live_timer_get_pin_id(app_id, key, &pin_id);
  if (prv_count_other_running(app_id, &pin_id, now) >= LIVE_TIMER_MAX_PER_APP) {
    return E_OUT_OF_RESOURCES;
  }

  // Replace the timer with this key, along with its reminder
  timeline_remove(&pin_id);

  char title_buffer[MAX_PIN_TITLE_LENGTH + 1];
  strncpy(title_buffer, title, sizeof(title_buffer) - 1);
  title_buffer[sizeof(title_buffer) - 1] = '\0';

  const TimerSpec spec = {
    .app_id = app_id,
    .key = key,
    .title = title_buffer,
    .mode = mode,
    .start_time = now,
    .end_time = now + duration_s,
    .style = style,
    .add_reminder = (mode == LiveTimerModeCountdown),
    .full_duration_s = full_duration_s,
  };
  const status_t rv = prv_write_timer(&spec);
  PBL_LOG_DBG("Live timer %" PRIu32 " started: %" PRId32, key, rv);
  return rv;
}

status_t live_timer_service_start(const Uuid *app_id, uint32_t key, const char *title,
                                  LiveTimerMode mode, uint32_t duration_s,
                                  const LiveTimerStyle *style) {
  return prv_start(app_id, key, title, mode, duration_s, style, 0);
}

//! Full length of a countdown as its reminder keeps it, which a snooze does not change
static uint32_t prv_get_full_duration_s(const Uuid *app_id, uint32_t key) {
  TimelineItemId reminder_id;
  live_timer_get_reminder_id(app_id, key, &reminder_id);
  TimelineItem reminder = {};
  if (reminder_db_read_item(&reminder, &reminder_id) != 0) {
    return 0;
  }
  const uint32_t duration_s = live_timer_get_duration_s(&reminder);
  timeline_item_free_allocated_buffer(&reminder);
  return duration_s;
}

static bool prv_is_running(const TimelineItem *pin, time_t now) {
  return (now < (pin->header.timestamp + (pin->header.duration * PBL_SEC_PER_MIN))) &&
         (pin->header.layout == LayoutIdLiveTimer);
}

status_t live_timer_service_set_style(const Uuid *app_id, uint32_t key,
                                      const LiveTimerStyle *style) {
  const LiveTimerStyle default_style = LIVE_TIMER_STYLE_DEFAULT;
  style = style ?: &default_style;
  if (!live_timer_style_is_valid(style)) {
    return E_INVALID_ARGUMENT;
  }

  TimelineItemId pin_id;
  live_timer_get_pin_id(app_id, key, &pin_id);
  TimelineItem pin = {};
  if (pin_db_get(&pin_id, &pin) != 0) {
    return E_DOES_NOT_EXIST;
  }
  const time_t now = pbl_realtime();
  status_t rv;
  if (!prv_is_running(&pin, now)) {
    rv = E_DOES_NOT_EXIST;
    goto done;
  }

  const LiveTimerMode mode =
      attribute_get_uint8(&pin.attr_list, AttributeIdLiveTimerMode, LiveTimerModeCountdown);
  const time_t end_time = attribute_get_time(&pin.attr_list, AttributeIdLiveTimerEnd, now);
  char title[MAX_PIN_TITLE_LENGTH + 1];
  strncpy(title, attribute_get_string(&pin.attr_list, AttributeIdTitle, ""), sizeof(title) - 1);
  title[sizeof(title) - 1] = '\0';

  const TimerSpec spec = {
    .app_id = app_id,
    .key = key,
    .title = title,
    .mode = mode,
    .start_time = pin.header.timestamp,
    .end_time = end_time,
    .style = style,
    .add_reminder = ((mode == LiveTimerModeCountdown) && (now < end_time)),
    .full_duration_s = prv_get_full_duration_s(app_id, key),
  };
  timeline_remove(&pin_id);
  rv = prv_write_timer(&spec);

done:
  timeline_item_free_allocated_buffer(&pin);
  return rv;
}

status_t live_timer_service_cancel(const Uuid *app_id, uint32_t key) {
  TimelineItemId pin_id;
  live_timer_get_pin_id(app_id, key, &pin_id);
  if (!timeline_exists(&pin_id)) {
    return E_DOES_NOT_EXIST;
  }
  timeline_remove(&pin_id);
  return S_SUCCESS;
}

int32_t live_timer_service_get_seconds(const Uuid *app_id, uint32_t key) {
  TimelineItemId pin_id;
  live_timer_get_pin_id(app_id, key, &pin_id);
  TimelineItem pin = {};
  if (pin_db_get(&pin_id, &pin) != 0) {
    return E_DOES_NOT_EXIST;
  }
  const time_t now = pbl_realtime();
  int32_t rv = E_DOES_NOT_EXIST;
  if (prv_is_running(&pin, now)) {
    const LiveTimerMode mode =
        attribute_get_uint8(&pin.attr_list, AttributeIdLiveTimerMode, LiveTimerModeCountdown);
    const time_t end_time = attribute_get_time(&pin.attr_list, AttributeIdLiveTimerEnd, now);
    rv = (int32_t)live_timer_get_counter_seconds(mode, pin.header.timestamp, end_time, now);
  }
  timeline_item_free_allocated_buffer(&pin);
  return rv;
}

////////////////////////////
// Finish popup
////////////////////////////

bool live_timer_is_finish_reminder(const TimelineItem *item) {
  return (item->header.type == TimelineItemTypeReminder) &&
         attribute_find(&item->attr_list, AttributeIdLiveTimerMode);
}

uint32_t live_timer_get_snooze_s(const TimelineItem *reminder) {
  return attribute_get_uint32(&reminder->attr_list, AttributeIdLiveTimerSnooze,
                              LIVE_TIMER_DEFAULT_SNOOZE_S);
}

uint32_t live_timer_get_duration_s(const TimelineItem *reminder) {
  return attribute_get_uint32(&reminder->attr_list, AttributeIdLiveTimerDuration, 0);
}

static GColor prv_get_color(const AttributeList *list, AttributeId id) {
  return (GColor){.argb = attribute_get_uint8(list, id, GColorClearARGB8)};
}

//! The app and key of a live timer, and whether it peeks, from its pin
static bool prv_get_owner(const TimelineItem *reminder, Uuid *app_id_out, uint32_t *key_out,
                          bool *persistent_out) {
  if (!live_timer_is_finish_reminder(reminder)) {
    return false;
  }
  TimelineItem pin = {};
  if (pin_db_get(&reminder->header.parent_id, &pin) != 0) {
    return false;
  }
  bool found = false;
  if (pin.header.layout == LayoutIdLiveTimer) {
    *app_id_out = pin.header.parent_id;
    *persistent_out = pin.header.persistent;
    // The key is the Open App action's launch code
    for (int i = 0; i < pin.action_group.num_actions; i++) {
      const TimelineItemAction *action = &pin.action_group.actions[i];
      if (action->type == TimelineItemActionTypeOpenWatchApp) {
        *key_out = attribute_get_uint32(&action->attr_list, AttributeIdLaunchCode, 0);
        found = true;
        break;
      }
    }
  }
  timeline_item_free_allocated_buffer(&pin);
  return found;
}

status_t live_timer_service_restart_from_reminder(const TimelineItem *reminder,
                                                  uint32_t duration_s) {
  Uuid app_id;
  uint32_t key;
  bool persistent;
  if (!prv_get_owner(reminder, &app_id, &key, &persistent)) {
    return E_DOES_NOT_EXIST;
  }
  const AttributeList *attrs = &reminder->attr_list;
  LiveTimerStyle style = LIVE_TIMER_STYLE_DEFAULT;
  style.background_color = prv_get_color(attrs, AttributeIdBgColor);
  style.text_color = prv_get_color(attrs, AttributeIdPrimaryColor);
  style.accent_color = prv_get_color(attrs, AttributeIdSecondaryColor);
  const uint32_t icon = attribute_get_uint32(attrs, AttributeIdIconPin, 0);
  style.icon = (icon == TIMELINE_RESOURCE_ALARM_CLOCK) ? 0 : icon;
  style.digits = attribute_get_uint8(attrs, AttributeIdLiveTimerDigits, LiveTimerDigitsMedium);
  style.vibe = attribute_get_uint8(attrs, AttributeIdLiveTimerVibe, LiveTimerVibeDefault);
  style.text_size = attribute_get_uint8(attrs, AttributeIdLiveTimerText, LiveTimerTextDefault);
  style.hide_from_peek = !persistent;
  style.snooze_s = live_timer_get_snooze_s(reminder);
  const char *finish_text = attribute_get_string(attrs, AttributeIdBody, "");
  if (strcmp(finish_text, pbl_i18n_get("Timer done", &style)) != 0) {
    strncpy(style.finish_text, finish_text, sizeof(style.finish_text) - 1);
  }
  pbl_i18n_free_all(&style);

  char title[MAX_PIN_TITLE_LENGTH + 1];
  strncpy(title, attribute_get_string(attrs, AttributeIdTitle, ""), sizeof(title) - 1);
  title[sizeof(title) - 1] = '\0';
  // A snooze keeps the full length for a later Restart
  return prv_start(&app_id, key, title, LiveTimerModeCountdown, duration_s, &style,
                   live_timer_get_duration_s(reminder));
}

status_t live_timer_service_cancel_from_reminder(const TimelineItem *reminder) {
  Uuid app_id;
  uint32_t key;
  bool persistent;
  if (!prv_get_owner(reminder, &app_id, &key, &persistent)) {
    return E_DOES_NOT_EXIST;
  }
  return live_timer_service_cancel(&app_id, key);
}

////////////////////////////
// Syscalls
////////////////////////////

static const Uuid *prv_current_app_id(void) {
  return &sys_process_manager_get_current_process_md()->uuid;
}

PBL_SYSCALL(status_t, sys_live_timer_start, (VAL, uint32_t, key), (STR, const char *, title),
            (VAL, LiveTimerMode, mode), (VAL, uint32_t, duration_s),
            (IN_OPT, const LiveTimerStyle *, style)) {
  return live_timer_service_start(prv_current_app_id(), key, title, mode, duration_s, style);
}

PBL_SYSCALL(status_t, sys_live_timer_set_style, (VAL, uint32_t, key),
            (IN_OPT, const LiveTimerStyle *, style)) {
  return live_timer_service_set_style(prv_current_app_id(), key, style);
}

PBL_SYSCALL(status_t, sys_live_timer_cancel, (VAL, uint32_t, key)) {
  return live_timer_service_cancel(prv_current_app_id(), key);
}

PBL_SYSCALL(int32_t, sys_live_timer_get_seconds, (VAL, uint32_t, key)) {
  return live_timer_service_get_seconds(prv_current_app_id(), key);
}

void live_timer_service_handle_reminder_triggered(const TimelineItemId *reminder_id) {
  TimelineItem reminder = {};
  if (reminder_db_read_item(&reminder, (TimelineItemId *)reminder_id) != 0) {
    return;
  }
  const TimelineItemId pin_id = reminder.header.parent_id;
  timeline_item_free_allocated_buffer(&reminder);

  TimelineItem pin = {};
  if (pin_db_get(&pin_id, &pin) != 0) {
    return;
  }
  const bool is_live_timer = (pin.header.layout == LayoutIdLiveTimer);
  const uint8_t status = pin.header.status;
  timeline_item_free_allocated_buffer(&pin);
  if (!is_live_timer || (status & TimelineItemStatusDismissed)) {
    return;
  }
  pin_db_set_status_bits(&pin_id, status | TimelineItemStatusDismissed);
  timeline_event_refresh();
}
