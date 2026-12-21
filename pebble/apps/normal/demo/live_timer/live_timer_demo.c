/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

// Starts and restyles live timers through the same API watch apps use.

#include <string.h>

#include <pbl/logging/logging.h>
#include <pbl/util/size.h>

#include <pebble/applib/app.h>
#include <pebble/applib/live_timer.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/option_menu_window.h>

enum {
  TeaKey = 1,
  QuickKey = 2,
  RunKey = 3,
};

typedef enum {
  DemoTea,
  DemoQuick,
  DemoStopwatch,
  DemoRestyleTea,
  DemoCancelAll,
  DemoCount,
} Demo;

static const char *const s_demo_names[DemoCount] = {
  [DemoTea] = "Tea, 4 min",          [DemoQuick] = "Quick, 15 s",
  [DemoStopwatch] = "Run stopwatch", [DemoRestyleTea] = "Restyle tea",
  [DemoCancelAll] = "Cancel all",
};

static void prv_run_demo(Demo demo) {
  LiveTimerStyle style = LIVE_TIMER_STYLE_DEFAULT;
  status_t rv = S_SUCCESS;
  switch (demo) {
    case DemoTea:
      style.background_color = GColorJaegerGreen;
      style.text_color = GColorWhite;
      style.digits = LiveTimerDigitsLarge;
      style.vibe = LiveTimerVibeDouble;
      style.text_size = LiveTimerTextLarge;
      rv = live_timer_start(TeaKey, "Tea", LiveTimerModeCountdown, 4 * 60, &style);
      break;
    case DemoQuick:
      style.background_color = GColorRed;
      style.text_color = GColorWhite;
      style.vibe = LiveTimerVibeInsistent;
      style.text_size = LiveTimerTextLarge;
      strncpy(style.finish_text, "Time's up!", sizeof(style.finish_text) - 1);
      style.snooze_s = 30;
      rv = live_timer_start(QuickKey, "Quick timer", LiveTimerModeCountdown, 15, &style);
      break;
    case DemoStopwatch:
      style.background_color = GColorCobaltBlue;
      style.text_color = GColorWhite;
      style.digits = LiveTimerDigitsSmall;
      rv = live_timer_start(RunKey, "Run", LiveTimerModeStopwatch, 0, &style);
      break;
    case DemoRestyleTea:
      style.background_color = GColorPurple;
      style.text_color = GColorYellow;
      style.digits = LiveTimerDigitsMedium;
      rv = live_timer_set_style(TeaKey, &style);
      break;
    case DemoCancelAll:
      live_timer_cancel(TeaKey);
      live_timer_cancel(QuickKey);
      live_timer_cancel(RunKey);
      break;
    case DemoCount:
      break;
  }
  PBL_LOG_INFO("Live timer demo %d: %d", demo, (int)rv);
}

static void prv_menu_select(OptionMenu *option_menu, int selection, void *context) {
  prv_run_demo(selection);
  app_window_stack_pop(true);
}

static uint16_t prv_menu_get_num_rows(OptionMenu *option_menu, void *context) {
  return DemoCount;
}

static void prv_menu_draw_row(OptionMenu *option_menu, GContext *ctx, const Layer *cell_layer,
                              const GRect *text_frame, uint32_t row, bool selected, void *context) {
  option_menu_system_draw_row(option_menu, ctx, cell_layer, text_frame, s_demo_names[row], selected,
                              context);
}

static void prv_menu_unload(OptionMenu *option_menu, void *context) {
  option_menu_destroy(option_menu);
}

static void prv_main(void) {
  OptionMenu *option_menu = option_menu_create();
  const OptionMenuConfig config = {
    .title = "Live Timers",
    .choice = OPTION_MENU_CHOICE_NONE,
    .status_colors = {GColorDarkGray, GColorWhite},
    .highlight_colors = {GColorLightGray, GColorBlack},
  };
  option_menu_configure(option_menu, &config);
  option_menu_set_callbacks(option_menu,
                            &(OptionMenuCallbacks){
                              .select = prv_menu_select,
                              .get_num_rows = prv_menu_get_num_rows,
                              .draw_row = prv_menu_draw_row,
                              .unload = prv_menu_unload,
                            },
                            option_menu);
  app_window_stack_push(&option_menu->window, true);
  app_event_loop();
}

const PebbleProcessMd *live_timer_demo_get_app_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common =
        {
          .main_func = prv_main,
          // UUID: 4c54d3a0-9f21-4b7e-8c55-2e6f1a0b7d31
          .uuid =
              {0x4c, 0x54, 0xd3, 0xa0, 0x9f, 0x21, 0x4b, 0x7e, 0x8c, 0x55, 0x2e, 0x6f, 0x1a, 0x0b,
               0x7d, 0x31},
        },
    .name = "Live Timer Demo",
  };
  return (const PebbleProcessMd *)&s_app_info;
}
