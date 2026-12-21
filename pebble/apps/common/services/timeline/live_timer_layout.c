/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/time.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <font_resource_keys.auto.h>
#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/preferred_content_size.h>
#include <pebble/services/timeline/live_timer.h>
#include <pebble/services/timeline/live_timer_layout.h>
#include <pebble/services/timeline/timeline_layout.h>
#include <resource/timeline_resource_ids.auto.h>

#define CARD_MARGIN_TOP PBL_IF_RECT_ELSE(3, 10)

// Long enough for "23:59:59" and a translated "left" or "Done"
#define COUNTER_BUFFER_LENGTH (32)

static LiveTimerMode prv_get_mode(const LayoutLayer *layout) {
  return attribute_get_uint8(layout->attributes, AttributeIdLiveTimerMode, LiveTimerModeCountdown);
}

static uint32_t prv_get_seconds(const LayoutLayer *layout_ref) {
  const TimelineLayout *layout = (const TimelineLayout *)layout_ref;
  const time_t end_time =
      attribute_get_time(layout_ref->attributes, AttributeIdLiveTimerEnd, layout->info->end_time);
  return live_timer_get_counter_seconds(prv_get_mode(layout_ref), layout->info->timestamp, end_time,
                                        pbl_realtime());
}

static bool prv_is_done(const LayoutLayer *layout) {
  return (prv_get_mode(layout) == LiveTimerModeCountdown) && (prv_get_seconds(layout) == 0);
}

static bool prv_has_large_text(const LayoutLayer *layout) {
  return (attribute_get_uint8(layout->attributes, AttributeIdLiveTimerText, LiveTimerTextDefault) ==
          LiveTimerTextLarge);
}

static bool prv_has_large_peek_text(const TimelineLayout *layout) {
  return prv_has_large_text(&layout->layout_layer);
}

// "4:32 left", "12:07" or "Done", for the pin and peek views. A large peek shows only the digits,
// since its font has no letters.
static void prv_secondary_text_update(const LayoutLayer *layout,
                                      const LayoutNodeTextDynamicConfig *config, char *buffer,
                                      bool render) {
  if ((layout->mode == LayoutLayerModePeek) && prv_has_large_text(layout)) {
    live_timer_format_counter(prv_get_seconds(layout), buffer, config->buffer_size);
    return;
  }
  if (prv_is_done(layout)) {
    strncpy(buffer, pbl_i18n_get("Done", layout), config->buffer_size);
    buffer[config->buffer_size - 1] = '\0';
    return;
  }
  char counter[COUNTER_BUFFER_LENGTH];
  live_timer_format_counter(prv_get_seconds(layout), counter, sizeof(counter));
  if (prv_get_mode(layout) == LiveTimerModeCountdown) {
    /// Time left on a timer, e.g. "4:32 left"
    snprintf(buffer, config->buffer_size, pbl_i18n_get("%s left", layout), counter);
  } else {
    strncpy(buffer, counter, config->buffer_size);
    buffer[config->buffer_size - 1] = '\0';
  }
}

//////////////////////////////////////////
//  Card Mode
//////////////////////////////////////////

static void prv_counter_update(const LayoutLayer *layout, const LayoutNodeTextDynamicConfig *config,
                               char *buffer, bool render) {
  live_timer_format_counter(prv_get_seconds(layout), buffer, config->buffer_size);
}

static void prv_status_update(const LayoutLayer *layout, const LayoutNodeTextDynamicConfig *config,
                              char *buffer, bool render) {
  const char *status = prv_is_done(layout) ? pbl_i18n_noop("Done")
                       : (prv_get_mode(layout) == LiveTimerModeCountdown)
                           ? pbl_i18n_noop("Remaining")
                           : pbl_i18n_noop("Elapsed");
  strncpy(buffer, pbl_i18n_get(status, layout), config->buffer_size);
  buffer[config->buffer_size - 1] = '\0';
}

static GTextNode *prv_counter_node_constructor(const LayoutLayer *layout,
                                               const LayoutNodeConstructorConfig *config) {
  static const char *const s_font_keys[] = {
    [LiveTimerDigitsSmall] = FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM,
    [LiveTimerDigitsMedium] = FONT_KEY_LECO_32_BOLD_NUMBERS,
    [LiveTimerDigitsLarge] = FONT_KEY_LECO_42_NUMBERS,
  };
  LiveTimerDigits digits =
      attribute_get_uint8(layout->attributes, AttributeIdLiveTimerDigits, LiveTimerDigitsMedium);
  if (digits > LiveTimerDigitsLarge) {
    digits = LiveTimerDigitsMedium;
  }
  const LayoutNodeTextDynamicConfig counter_config = {
    .text.extent.node.type = LayoutNodeType_TextDynamic,
    .update = prv_counter_update,
    .buffer_size = COUNTER_BUFFER_LENGTH,
    .text.font_key = s_font_keys[digits],
    .text.alignment = LayoutTextAlignment_Center,
    .text.extent.margin.h = 4,
  };
  return layout_create_text_node_from_config(layout, &counter_config.text.extent.node);
}

static GTextNode *prv_card_view_constructor(TimelineLayout *timeline_layout) {
  static const LayoutNodeExtentConfig s_icon_config = {
    .node.type = LayoutNodeType_TimelineIcon,
    .margin.h = PBL_IF_RECT_ELSE(3, 1),
  };
  static const LayoutNodeTextAttributeConfig s_title_config = {
    .text.extent.node.type = LayoutNodeType_TextAttribute,
    .attr_id = AttributeIdTitle,
    .text.style = LayoutContentSize_Auto,
    .text.style_font = TextStyleFont_Title,
    .text.alignment = LayoutTextAlignment_Center,
    .text.fixed_lines = 2,
    .text.extent.margin.h = 4,
  };
  static const LayoutNodeConstructorConfig s_counter_config = {
    .extent.node.type = LayoutNodeType_Constructor,
    .constructor = prv_counter_node_constructor,
  };
  static const LayoutNodeTextDynamicConfig s_status_config = {
    .text.extent.node.type = LayoutNodeType_TextDynamic,
    .update = prv_status_update,
    .buffer_size = COUNTER_BUFFER_LENGTH,
    .text.style = LayoutContentSize_Auto,
    .text.style_font = TextStyleFont_Header,
    .text.alignment = LayoutTextAlignment_Center,
  };
  static const LayoutNodeConfig *const s_vertical_config_nodes[] = {
    &s_icon_config.node,
    &s_title_config.text.extent.node,
    &s_counter_config.extent.node,
    &s_status_config.text.extent.node,
  };
  static const LayoutNodeVerticalConfig s_vertical_config = {
    .container.extent.node.type = LayoutNodeType_Vertical,
    .container.num_nodes = PBL_ARRAY_SIZE(s_vertical_config_nodes),
    .container.nodes = (LayoutNodeConfig **)&s_vertical_config_nodes,
    .container.extent.offset.y = CARD_MARGIN_TOP,
    .container.extent.margin.h = CARD_MARGIN_TOP,
  };

  return layout_create_text_node_from_config(&timeline_layout->layout_layer,
                                             &s_vertical_config.container.extent.node);
}

//////////////////////////////////////////
// LayoutLayer API
//////////////////////////////////////////

bool live_timer_layout_verify(bool existing_attributes[]) {
  return (existing_attributes[AttributeIdTitle] && existing_attributes[AttributeIdLiveTimerMode]);
}

LayoutLayer *live_timer_layout_create(const LayoutLayerConfig *config) {
  LiveTimerLayout *layout = applib_zalloc(sizeof(LiveTimerLayout));

  static const TimelineLayoutImpl s_timeline_layout_impl = {
    .attributes = {AttributeIdTitle, AttributeIdSubtitle},
    .default_colors =
        {{.argb = GColorBlackARGB8},
         {.argb = GColorWhiteARGB8},
         {.argb = GColorVividCeruleanARGB8}},
    .default_icon = TIMELINE_RESOURCE_ALARM_CLOCK,
    .card_icon_align = GAlignCenter,
    .card_icon_size = TimelineResourceSizeSmall,
    .card_view_constructor = prv_card_view_constructor,
    .secondary_text_update = prv_secondary_text_update,
    .refresh_interval_ms = PBL_MSEC_PER_SEC,
    .styled_peek = true,
    .has_large_peek_text = prv_has_large_peek_text,
  };

  timeline_layout_init((TimelineLayout *)layout, config, &s_timeline_layout_impl);

  return (LayoutLayer *)layout;
}
