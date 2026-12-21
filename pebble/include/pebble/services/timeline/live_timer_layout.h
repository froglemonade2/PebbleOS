/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "layout_layer.h"
#include "timeline_layout.h"

/**
 * @defgroup services_timeline_live_timer_layout Live timer layout
 * @ingroup services_timeline
 * @brief Layout of live timer pins (LayoutIdLiveTimer).
 *
 * The pin and peek views show the counter as their secondary text and the card shows it in large
 * digits; all of them redraw every second. See @ref services_timeline_live_timer.
 * @{
 */

/** @brief Live timer pin layout. */
typedef struct {
  /** Base timeline layout. */
  TimelineLayout timeline_layout;
} LiveTimerLayout;

/**
 * @brief Create a live timer layout.
 *
 * @param config Configuration; its context must be a TimelineLayoutInfo.
 * @return New layout, allocated on the calling task's heap.
 */
LayoutLayer *live_timer_layout_create(const LayoutLayerConfig *config);

/**
 * @brief Check the attributes of a live timer pin.
 *
 * @param existing_attributes Array of NumAttributeIds flags, indexed by AttributeId.
 * @return true if a title and a mode are present.
 */
bool live_timer_layout_verify(bool existing_attributes[]);

/** @} */
