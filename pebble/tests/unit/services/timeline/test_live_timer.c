/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/time.h>
#include <pbl/util/units.h>
#include <pbl/util/uuid.h>

#include <pbl_test.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/app_cache.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/blob_db/reminder_db.h>
#include <pebble/services/timeline/live_timer.h>
#include <pebble/services/timeline/reminders.h>
#include <pebble/services/timeline/timeline.h>
#include <pebble/syscalls.h>
#include <resource/timeline_resource_ids.auto.h>

// Fakes
////////////////////////////////////////////////////////////////

#include <fake_cron.h>
#include <fake_pbl_malloc.h>
#include <fake_pebble_tasks.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>

static time_t s_now;

time_t pbl_realtime(void) {
  return s_now;
}

uint64_t pbl_uptime_ticks(void) {
  return 0;
}

void main_work_call(void (*callback)(void *data), void *data) {
  callback(data);
}

void main_work_call_copy(void (*fn)(void *data), const void *data, size_t size) {
}

// Stubs
////////////////////////////////////////////////////////////////

const char *pbl_i18n_get(const char *msgid, const void *owner) {
  return msgid;
}

void pbl_i18n_free_all(const void *owner) {
}

bool timeline_add(TimelineItem *item) {
  return (pin_db_insert_item(item) == 0);
}

bool timeline_remove(const Uuid *id) {
  return (pin_db_delete((uint8_t *)id, UUID_SIZE) == 0);
}

bool timeline_exists(Uuid *id) {
  return (pin_db_get_len((uint8_t *)id, UUID_SIZE) > 0);
}

const char *timeline_get_private_data_source(Uuid *parent_id) {
  return nullptr;
}

AppInstallId app_install_get_id_for_uuid(const Uuid *uuid) {
  return 1;
}

bool app_cache_entry_exists(AppInstallId install_id) {
  return true;
}

int app_cache_app_launched(AppInstallId install_id) {
  return 0;
}

static PebbleProcessMd s_app_md;

const PebbleProcessMd *sys_process_manager_get_current_process_md(void) {
  return &s_app_md;
}

// Fixture
////////////////////////////////////////////////////////////////

static const Uuid s_app_a = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
                             0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x00};
static const Uuid s_app_b = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
                             0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10};

#define START_TIME 1767225600 // 2026-01-01 00:00:00 UTC

PBL_TEST_SETUP(live_timer) {
  s_now = START_TIME;
  s_app_md = (PebbleProcessMd){};
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pin_db_init();
  reminder_db_init();
  pbl_test_assert_eq(reminders_init(), 0);
}

PBL_TEST_TEARDOWN(live_timer) {
}

static bool prv_get_pin(const Uuid *app, uint32_t key, TimelineItem *pin_out) {
  TimelineItemId id;
  live_timer_get_pin_id(app, key, &id);
  return (pin_db_get(&id, pin_out) == 0);
}

static bool prv_get_reminder(const Uuid *app, uint32_t key, TimelineItem *reminder_out) {
  TimelineItemId id;
  live_timer_get_reminder_id(app, key, &id);
  return (reminder_db_read_item(reminder_out, &id) == 0);
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(live_timer, ids_are_stable_and_distinct) {
  TimelineItemId a1, a1_again, a2, b1, reminder_a1;
  live_timer_get_pin_id(&s_app_a, 1, &a1);
  live_timer_get_pin_id(&s_app_a, 1, &a1_again);
  live_timer_get_pin_id(&s_app_a, 2, &a2);
  live_timer_get_pin_id(&s_app_b, 1, &b1);
  live_timer_get_reminder_id(&s_app_a, 1, &reminder_a1);
  pbl_test_assert(uuid_equal(&a1, &a1_again));
  pbl_test_assert(!uuid_equal(&a1, &a2));
  pbl_test_assert(!uuid_equal(&a1, &b1));
  pbl_test_assert(!uuid_equal(&a1, &reminder_a1));
  pbl_test_assert(!uuid_equal(&a1, &s_app_a));
}

PBL_TEST(live_timer, format_counter) {
  char buffer[16];
  live_timer_format_counter(0, buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "0:00");
  live_timer_format_counter(272, buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "4:32");
  live_timer_format_counter(3599, buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "59:59");
  live_timer_format_counter(3600 + 5 * 60 + 9, buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "1:05:09");
}

PBL_TEST(live_timer, counter_seconds) {
  const time_t start = START_TIME;
  const time_t end = start + 90;
  pbl_test_assert_eq(live_timer_get_counter_seconds(LiveTimerModeCountdown, start, end, start), 90);
  pbl_test_assert_eq(live_timer_get_counter_seconds(LiveTimerModeCountdown, start, end, start + 30),
                     60);
  pbl_test_assert_eq(live_timer_get_counter_seconds(LiveTimerModeCountdown, start, end, end + 5),
                     0);
  pbl_test_assert_eq(live_timer_get_counter_seconds(LiveTimerModeStopwatch, start, 0, start + 75),
                     75);
  pbl_test_assert_eq(live_timer_get_counter_seconds(LiveTimerModeStopwatch, start, 0, start - 5),
                     0);
  pbl_test_assert_eq(
      live_timer_get_counter_seconds(LiveTimerModeStopwatch, start, 0, start + 2 * PBL_SEC_PER_DAY),
      LIVE_TIMER_MAX_DURATION_S);
}

PBL_TEST(live_timer, countdown_creates_pin_and_reminder) {
  LiveTimerStyle style = LIVE_TIMER_STYLE_DEFAULT;
  style.background_color = GColorJaegerGreen;
  style.digits = LiveTimerDigitsLarge;
  style.vibe = LiveTimerVibeDouble;
  style.text_size = LiveTimerTextLarge;
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 7, "Tea", LiveTimerModeCountdown, 90, &style), S_SUCCESS);

  TimelineItem pin = {};
  pbl_test_assert(prv_get_pin(&s_app_a, 7, &pin));
  pbl_test_assert_eq(pin.header.layout, LayoutIdLiveTimer);
  pbl_test_assert_eq(pin.header.type, TimelineItemTypePin);
  pbl_test_assert(uuid_equal(&pin.header.parent_id, &s_app_a));
  pbl_test_assert_eq(pin.header.timestamp, START_TIME);
  pbl_test_assert_eq(pin.header.duration, 2); // 90 s, rounded up to the minute
  pbl_test_assert(pin.header.from_watch);
  pbl_test_assert(pin.header.persistent);
  pbl_test_assert(!pin.header.dismissed);
  pbl_test_assert_str_eq(attribute_get_string(&pin.attr_list, AttributeIdTitle, ""), "Tea");
  pbl_test_assert_eq(attribute_get_time(&pin.attr_list, AttributeIdLiveTimerEnd, 0),
                     START_TIME + 90);
  pbl_test_assert_eq(attribute_get_uint8(&pin.attr_list, AttributeIdLiveTimerDigits, 0xff),
                     LiveTimerDigitsLarge);
  pbl_test_assert_eq(attribute_get_uint8(&pin.attr_list, AttributeIdLiveTimerText, 0xff),
                     LiveTimerTextLarge);
  pbl_test_assert_eq(attribute_get_uint8(&pin.attr_list, AttributeIdBgColor, 0),
                     GColorJaegerGreenARGB8);
  pbl_test_assert(!attribute_find(&pin.attr_list, AttributeIdPrimaryColor));
  pbl_test_assert_eq(attribute_get_uint32(&pin.attr_list, AttributeIdIconPin, 0),
                     TIMELINE_RESOURCE_ALARM_CLOCK);
  pbl_test_assert_eq(pin.action_group.num_actions, 2);
  timeline_item_free_allocated_buffer(&pin);

  TimelineItem reminder = {};
  pbl_test_assert(prv_get_reminder(&s_app_a, 7, &reminder));
  pbl_test_assert_eq(reminder.header.type, TimelineItemTypeReminder);
  pbl_test_assert_eq(reminder.header.timestamp, START_TIME + 90);
  TimelineItemId pin_id;
  live_timer_get_pin_id(&s_app_a, 7, &pin_id);
  pbl_test_assert(uuid_equal(&reminder.header.parent_id, &pin_id));
  Uint32List *vibe = attribute_get_uint32_list(&reminder.attr_list, AttributeIdVibrationPattern);
  pbl_test_assert(vibe);
  pbl_test_assert_eq(vibe->num_values, 3);
  pbl_test_assert_eq(attribute_get_uint8(&reminder.attr_list, AttributeIdLiveTimerText, 0xff),
                     LiveTimerTextLarge);
  pbl_test_assert_eq(attribute_get_uint32(&reminder.attr_list, AttributeIdLiveTimerDuration, 0),
                     90);
  pbl_test_assert_str_eq(attribute_get_string(&reminder.attr_list, AttributeIdBody, ""),
                         "Timer done");
  timeline_item_free_allocated_buffer(&reminder);

  s_now += 30;
  pbl_test_assert_eq(live_timer_service_get_seconds(&s_app_a, 7), 60);
}

PBL_TEST(live_timer, stopwatch_has_no_reminder) {
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 1, "Run", LiveTimerModeStopwatch, 0, nullptr), S_SUCCESS);
  TimelineItem pin = {};
  pbl_test_assert(prv_get_pin(&s_app_a, 1, &pin));
  pbl_test_assert_eq(pin.header.duration, LIVE_TIMER_MAX_DURATION_S / PBL_SEC_PER_MIN);
  pbl_test_assert(!attribute_find(&pin.attr_list, AttributeIdLiveTimerEnd));
  // The default text size is left out
  pbl_test_assert(!attribute_find(&pin.attr_list, AttributeIdLiveTimerText));
  timeline_item_free_allocated_buffer(&pin);

  TimelineItem reminder = {};
  pbl_test_assert(!prv_get_reminder(&s_app_a, 1, &reminder));

  s_now += 125;
  pbl_test_assert_eq(live_timer_service_get_seconds(&s_app_a, 1), 125);
}

PBL_TEST(live_timer, invalid_arguments) {
  pbl_test_assert_eq(live_timer_service_start(&s_app_a, 1, "", LiveTimerModeCountdown, 60, nullptr),
                     E_INVALID_ARGUMENT);
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 1, nullptr, LiveTimerModeCountdown, 60, nullptr),
      E_INVALID_ARGUMENT);
  pbl_test_assert_eq(live_timer_service_start(&s_app_a, 1, "T", LiveTimerModeCountdown, 0, nullptr),
                     E_INVALID_ARGUMENT);
  pbl_test_assert_eq(live_timer_service_start(&s_app_a, 1, "T", LiveTimerModeCountdown,
                                              LIVE_TIMER_MAX_DURATION_S + 1, nullptr),
                     E_INVALID_ARGUMENT);
  pbl_test_assert_eq(live_timer_service_start(&s_app_a, 1, "T", (LiveTimerMode)9, 60, nullptr),
                     E_INVALID_ARGUMENT);
  LiveTimerStyle style = LIVE_TIMER_STYLE_DEFAULT;
  style.digits = (LiveTimerDigits)7;
  pbl_test_assert_eq(live_timer_service_start(&s_app_a, 1, "T", LiveTimerModeCountdown, 60, &style),
                     E_INVALID_ARGUMENT);
  style = LIVE_TIMER_STYLE_DEFAULT;
  style.text_size = (LiveTimerText)5;
  pbl_test_assert_eq(live_timer_service_start(&s_app_a, 1, "T", LiveTimerModeCountdown, 60, &style),
                     E_INVALID_ARGUMENT);
  style = LIVE_TIMER_STYLE_DEFAULT;
  memset(style.finish_text, 'x', sizeof(style.finish_text));
  pbl_test_assert_eq(live_timer_service_start(&s_app_a, 1, "T", LiveTimerModeCountdown, 60, &style),
                     E_INVALID_ARGUMENT);
  TimelineItem pin = {};
  pbl_test_assert(!prv_get_pin(&s_app_a, 1, &pin));
}

PBL_TEST(live_timer, restart_replaces_timer) {
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 3, "First", LiveTimerModeCountdown, 600, nullptr),
      S_SUCCESS);
  s_now += 100;
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 3, "Second", LiveTimerModeCountdown, 60, nullptr),
      S_SUCCESS);
  TimelineItem pin = {};
  pbl_test_assert(prv_get_pin(&s_app_a, 3, &pin));
  pbl_test_assert_str_eq(attribute_get_string(&pin.attr_list, AttributeIdTitle, ""), "Second");
  pbl_test_assert_eq(pin.header.timestamp, START_TIME + 100);
  timeline_item_free_allocated_buffer(&pin);
  TimelineItem reminder = {};
  pbl_test_assert(prv_get_reminder(&s_app_a, 3, &reminder));
  pbl_test_assert_eq(reminder.header.timestamp, START_TIME + 160);
  timeline_item_free_allocated_buffer(&reminder);
}

PBL_TEST(live_timer, set_style_keeps_time) {
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 4, "Pasta", LiveTimerModeCountdown, 600, nullptr),
      S_SUCCESS);
  s_now += 200;

  LiveTimerStyle style = LIVE_TIMER_STYLE_DEFAULT;
  style.text_color = GColorWhite;
  style.background_color = GColorRed;
  style.hide_from_peek = true;
  pbl_test_assert_eq(live_timer_service_set_style(&s_app_a, 4, &style), S_SUCCESS);

  TimelineItem pin = {};
  pbl_test_assert(prv_get_pin(&s_app_a, 4, &pin));
  pbl_test_assert_str_eq(attribute_get_string(&pin.attr_list, AttributeIdTitle, ""), "Pasta");
  pbl_test_assert_eq(pin.header.timestamp, START_TIME);
  pbl_test_assert_eq(attribute_get_time(&pin.attr_list, AttributeIdLiveTimerEnd, 0),
                     START_TIME + 600);
  pbl_test_assert_eq(attribute_get_uint8(&pin.attr_list, AttributeIdBgColor, 0), GColorRedARGB8);
  pbl_test_assert_eq(attribute_get_uint8(&pin.attr_list, AttributeIdPrimaryColor, 0),
                     GColorWhiteARGB8);
  pbl_test_assert(!pin.header.persistent);
  pbl_test_assert(pin.header.dismissed);
  timeline_item_free_allocated_buffer(&pin);

  TimelineItem reminder = {};
  pbl_test_assert(prv_get_reminder(&s_app_a, 4, &reminder));
  pbl_test_assert_eq(reminder.header.timestamp, START_TIME + 600);
  timeline_item_free_allocated_buffer(&reminder);
  pbl_test_assert_eq(live_timer_service_get_seconds(&s_app_a, 4), 400);

  pbl_test_assert_eq(live_timer_service_set_style(&s_app_a, 99, &style), E_DOES_NOT_EXIST);
  pbl_test_assert_eq(live_timer_service_set_style(&s_app_b, 4, &style), E_DOES_NOT_EXIST);
}

PBL_TEST(live_timer, cancel_removes_pin_and_reminder) {
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 5, "Eggs", LiveTimerModeCountdown, 300, nullptr),
      S_SUCCESS);
  pbl_test_assert_eq(live_timer_service_cancel(&s_app_b, 5), E_DOES_NOT_EXIST);
  pbl_test_assert_eq(live_timer_service_cancel(&s_app_a, 5), S_SUCCESS);
  TimelineItem item = {};
  pbl_test_assert(!prv_get_pin(&s_app_a, 5, &item));
  pbl_test_assert(!prv_get_reminder(&s_app_a, 5, &item));
  pbl_test_assert_eq(live_timer_service_cancel(&s_app_a, 5), E_DOES_NOT_EXIST);
  pbl_test_assert_eq(live_timer_service_get_seconds(&s_app_a, 5), E_DOES_NOT_EXIST);
}

PBL_TEST(live_timer, finished_timer_is_not_running) {
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 6, "Nap", LiveTimerModeCountdown, 90, nullptr), S_SUCCESS);
  s_now += 91;
  pbl_test_assert_eq(live_timer_service_get_seconds(&s_app_a, 6), 0);
  s_now += 30; // past the pin's rounded-up minute
  pbl_test_assert_eq(live_timer_service_get_seconds(&s_app_a, 6), E_DOES_NOT_EXIST);
  pbl_test_assert_eq(live_timer_service_set_style(&s_app_a, 6, nullptr), E_DOES_NOT_EXIST);
}

PBL_TEST(live_timer, limit_per_app) {
  for (uint32_t key = 0; key < LIVE_TIMER_MAX_PER_APP; key++) {
    pbl_test_assert_eq(
        live_timer_service_start(&s_app_a, key, "T", LiveTimerModeCountdown, 600, nullptr),
        S_SUCCESS);
  }
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 100, "T", LiveTimerModeCountdown, 600, nullptr),
      E_OUT_OF_RESOURCES);
  // Restarting one of them is fine, and other apps have their own limit
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 0, "T", LiveTimerModeCountdown, 600, nullptr), S_SUCCESS);
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_b, 100, "T", LiveTimerModeCountdown, 600, nullptr),
      S_SUCCESS);
  // Finished timers do not count
  s_now += 601;
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 100, "T", LiveTimerModeCountdown, 600, nullptr),
      S_SUCCESS);
}

PBL_TEST(live_timer, syscalls_use_current_app) {
  s_app_md.uuid = s_app_b;
  LiveTimerStyle style = LIVE_TIMER_STYLE_DEFAULT;
  pbl_test_assert_eq(sys_live_timer_start(9, "Sys", LiveTimerModeCountdown, 120, &style),
                     S_SUCCESS);
  TimelineItem pin = {};
  pbl_test_assert(prv_get_pin(&s_app_b, 9, &pin));
  timeline_item_free_allocated_buffer(&pin);
  pbl_test_assert_eq(sys_live_timer_get_seconds(9), 120);
  pbl_test_assert_eq(sys_live_timer_set_style(9, nullptr), S_SUCCESS);
  pbl_test_assert_eq(sys_live_timer_cancel(9), S_SUCCESS);
  pbl_test_assert(!prv_get_pin(&s_app_b, 9, &pin));
}

PBL_TEST(live_timer, finish_text_shows_in_popup) {
  LiveTimerStyle style = LIVE_TIMER_STYLE_DEFAULT;
  strncpy(style.finish_text, "Alarm", sizeof(style.finish_text) - 1);
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 3, "Wake up", LiveTimerModeCountdown, 60, &style),
      S_SUCCESS);
  TimelineItem reminder = {};
  pbl_test_assert(prv_get_reminder(&s_app_a, 3, &reminder));
  pbl_test_assert_str_eq(attribute_get_string(&reminder.attr_list, AttributeIdBody, ""), "Alarm");
  timeline_item_free_allocated_buffer(&reminder);

  // A new style replaces the text, and an empty one brings back the default
  style.finish_text[0] = '\0';
  pbl_test_assert_eq(live_timer_service_set_style(&s_app_a, 3, &style), S_SUCCESS);
  pbl_test_assert(prv_get_reminder(&s_app_a, 3, &reminder));
  pbl_test_assert_str_eq(attribute_get_string(&reminder.attr_list, AttributeIdBody, ""),
                         "Timer done");
  timeline_item_free_allocated_buffer(&reminder);
}

PBL_TEST(live_timer, finished_countdown_leaves_peek) {
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 4, "Eggs", LiveTimerModeCountdown, 10, nullptr),
      S_SUCCESS);
  TimelineItemId reminder_id;
  live_timer_get_reminder_id(&s_app_a, 4, &reminder_id);

  // The pin lasts a whole minute, but leaves Timeline Peek once the reminder pops up
  live_timer_service_handle_reminder_triggered(&reminder_id);
  TimelineItem pin = {};
  pbl_test_assert(prv_get_pin(&s_app_a, 4, &pin));
  pbl_test_assert(pin.header.dismissed);
  pbl_test_assert(pin.header.persistent);
  timeline_item_free_allocated_buffer(&pin);

  // Reminders of anything else leave pins alone
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_a, 5, "Rice", LiveTimerModeCountdown, 600, nullptr),
      S_SUCCESS);
  TimelineItemId pin_id;
  live_timer_get_pin_id(&s_app_a, 5, &pin_id);
  live_timer_service_handle_reminder_triggered(&pin_id);
  pbl_test_assert(prv_get_pin(&s_app_a, 5, &pin));
  pbl_test_assert(!pin.header.dismissed);
  timeline_item_free_allocated_buffer(&pin);
}

PBL_TEST(live_timer, finish_popup_snooze_restart_dismiss) {
  LiveTimerStyle style = LIVE_TIMER_STYLE_DEFAULT;
  style.background_color = GColorRed;
  style.vibe = LiveTimerVibeLong;
  style.snooze_s = 60;
  strncpy(style.finish_text, "Alarm", sizeof(style.finish_text) - 1);
  pbl_test_assert_eq(
      live_timer_service_start(&s_app_b, 8, "Wake up", LiveTimerModeCountdown, 600, &style),
      S_SUCCESS);
  TimelineItem reminder = {};
  pbl_test_assert(prv_get_reminder(&s_app_b, 8, &reminder));
  pbl_test_assert(live_timer_is_finish_reminder(&reminder));
  pbl_test_assert_eq(live_timer_get_snooze_s(&reminder), 60);
  pbl_test_assert_eq(live_timer_get_duration_s(&reminder), 600);

  // Snooze runs the same timer, under the same key and style, for the snooze length
  s_now += 600;
  pbl_test_assert_eq(live_timer_service_restart_from_reminder(&reminder, 60), S_SUCCESS);
  timeline_item_free_allocated_buffer(&reminder);
  pbl_test_assert_eq(live_timer_service_get_seconds(&s_app_b, 8), 60);
  pbl_test_assert(prv_get_reminder(&s_app_b, 8, &reminder));
  pbl_test_assert_eq(reminder.header.timestamp, s_now + 60);
  pbl_test_assert_str_eq(attribute_get_string(&reminder.attr_list, AttributeIdTitle, ""),
                         "Wake up");
  pbl_test_assert_str_eq(attribute_get_string(&reminder.attr_list, AttributeIdBody, ""), "Alarm");
  pbl_test_assert_eq(attribute_get_uint8(&reminder.attr_list, AttributeIdBgColor, 0),
                     GColorRedARGB8);
  pbl_test_assert_eq(attribute_get_uint8(&reminder.attr_list, AttributeIdLiveTimerVibe, 0),
                     LiveTimerVibeLong);
  pbl_test_assert_eq(live_timer_get_snooze_s(&reminder), 60);
  // The snooze keeps the full length, through a restyle too
  pbl_test_assert_eq(live_timer_get_duration_s(&reminder), 600);
  timeline_item_free_allocated_buffer(&reminder);
  pbl_test_assert_eq(live_timer_service_set_style(&s_app_b, 8, &style), S_SUCCESS);
  pbl_test_assert(prv_get_reminder(&s_app_b, 8, &reminder));
  pbl_test_assert_eq(live_timer_get_duration_s(&reminder), 600);

  // Restart runs it for its full length again, not the snooze length
  s_now += 60;
  pbl_test_assert_eq(
      live_timer_service_restart_from_reminder(&reminder, live_timer_get_duration_s(&reminder)),
      S_SUCCESS);
  timeline_item_free_allocated_buffer(&reminder);
  pbl_test_assert_eq(live_timer_service_get_seconds(&s_app_b, 8), 600);

  // Dismiss cancels it
  pbl_test_assert(prv_get_reminder(&s_app_b, 8, &reminder));
  pbl_test_assert_eq(live_timer_service_cancel_from_reminder(&reminder), S_SUCCESS);
  timeline_item_free_allocated_buffer(&reminder);
  pbl_test_assert_eq(live_timer_service_get_seconds(&s_app_b, 8), E_DOES_NOT_EXIST);
  pbl_test_assert(!prv_get_reminder(&s_app_b, 8, &reminder));
}
