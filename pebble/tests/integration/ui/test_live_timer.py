# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Live timers, driven through the Live Timer Demo app (CONFIG_DEMO_APP_LIVE_TIMER)."""

import os
import time

import pytest
from pebble_harness.ui import Button

LIVE_TIMER_DEMO_UUID = "4c54d3a0-9f21-4b7e-8c55-2e6f1a0b7d31"

# Colors of the demo's styles, as the 8-bit framebuffer expands them
JAEGER_GREEN = (0, 170, 85)
PURPLE = (170, 0, 170)
RED = (255, 0, 0)

# Rows of the demo's menu
TEA, QUICK, STOPWATCH, RESTYLE_TEA, CANCEL_ALL = range(5)


def _save(image, name):
    out_dir = os.environ.get("LIVE_TIMER_SCREENSHOT_DIR")
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
        image.save(os.path.join(out_dir, f"{name}.png"))


def _run_demo(ui, row):
    ui.go_home()
    ui.launch_app(LIVE_TIMER_DEMO_UUID)
    ui.wait_idle()
    if "Live Timer Demo" not in " ".join(ui.window_stack()) and ui.top_window() is None:
        pytest.skip("firmware built without CONFIG_DEMO_APP_LIVE_TIMER")
    if row:
        ui.press(Button.DOWN, presses=row)
    ui.press(Button.SELECT)
    ui.go_home()


@pytest.fixture
def demo(ui):
    yield lambda row: _run_demo(ui, row)
    _run_demo(ui, CANCEL_ALL)


def _shows_color(image, color, min_pixels=1000):
    # The peek's background fills a band at the bottom, on rect and round displays
    return sum(1 for pixel in image.getdata() if pixel == color) >= min_pixels


def test_countdown_peeks_and_ticks(ui, demo):
    demo(TEA)
    assert "Timeline Peek" in ui.modal_stack(discreet=True)
    first = ui.screenshot()
    assert _shows_color(first, JAEGER_GREEN)
    _save(first, "01_watchface_peek_tea")
    time.sleep(2.5)
    second = ui.screenshot()
    _save(second, "02_watchface_peek_tea_ticked")
    # The counter in the peek redraws every second
    from PIL import ImageChops

    assert ImageChops.difference(first, second).getbbox() is not None


def test_restyle_changes_peek(ui, demo):
    demo(TEA)
    before = ui.screenshot()
    demo(RESTYLE_TEA)
    after = ui.screenshot()
    _save(after, "03_watchface_peek_restyled")
    assert _shows_color(before, JAEGER_GREEN)
    assert _shows_color(after, PURPLE)
    assert not _shows_color(after, JAEGER_GREEN)


def _wait_for_popup(ui, demo):
    demo(QUICK)
    deadline = time.monotonic() + 40
    while time.monotonic() < deadline:
        if ui.modal_stack():
            break
        time.sleep(1)
    image = ui.wait_idle()
    assert ui.modal_stack(), "no popup when the countdown finished"
    return image


def _choose_action(ui, index, screenshot_name=None):
    # The finish popup's actions: Snooze 30 s, Restart, Dismiss, Open App, then Quiet Time
    ui.press(Button.SELECT)
    time.sleep(1)
    if screenshot_name:
        _save(ui.screenshot(), screenshot_name)
    if index:
        ui.press(Button.DOWN, presses=index)
    ui.press(Button.SELECT)


def _wait_for_no_popup(ui, timeout=10):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and ui.modal_stack():
        time.sleep(0.5)
    assert not ui.modal_stack()


SNOOZE, RESTART, DISMISS, OPEN_APP = range(4)


def test_countdown_pops_up_when_done(ui, demo):
    image = _wait_for_popup(ui, demo)
    _save(image, "04_finish_popup")

    # Open App brings the app that owns the timer back up
    _choose_action(ui, OPEN_APP, "04b_finish_popup_actions")
    _wait_for_no_popup(ui)
    # The demo app shows its option menu
    assert "OptionMenu" in ui.window_stack()

    # The finished timer has left Timeline Peek, though its pin lasts the rest of the minute
    ui.go_home()
    time.sleep(1.5)
    image = ui.screenshot()
    _save(image, "04c_watchface_after_finish")
    assert not _shows_color(image, RED)


def test_finish_popup_snooze_runs_timer_again(ui, demo):
    _wait_for_popup(ui, demo)
    _choose_action(ui, SNOOZE)
    _wait_for_no_popup(ui)
    ui.go_home()
    time.sleep(1.5)
    image = ui.screenshot()
    _save(image, "04d_watchface_after_snooze")
    # The same timer counts down again, so it peeks in its own color
    assert _shows_color(image, RED)
    # And pops up again once the snooze is over
    deadline = time.monotonic() + 45
    while time.monotonic() < deadline and not ui.modal_stack():
        time.sleep(1)
    assert ui.modal_stack(), "no popup after the snooze"


def test_finish_popup_restart_and_dismiss(ui, demo):
    _wait_for_popup(ui, demo)
    _choose_action(ui, RESTART)
    _wait_for_no_popup(ui)
    ui.go_home()
    time.sleep(1.5)
    assert _shows_color(ui.screenshot(), RED)

    deadline = time.monotonic() + 40
    while time.monotonic() < deadline and not ui.modal_stack():
        time.sleep(1)
    assert ui.modal_stack(), "no popup after the restart"
    # Let the popup finish its entrance before opening its actions
    time.sleep(2)
    _choose_action(ui, DISMISS, "04f_second_popup_actions")
    _wait_for_no_popup(ui)
    ui.go_home()
    time.sleep(1.5)
    image = ui.screenshot()
    _save(image, "04e_watchface_after_dismiss")
    assert not _shows_color(image, RED)


def test_stopwatch_card(ui, demo):
    demo(STOPWATCH)
    time.sleep(3)
    # Open the timeline (Up from the watchface shows the past, Down the future/now)
    ui.press(Button.DOWN)
    # The counter keeps the screen changing, so wait a fixed time instead of for idle
    time.sleep(1.5)
    image = ui.screenshot()
    _save(image, "05_timeline_stopwatch_pin")
    ui.press(Button.SELECT)
    time.sleep(1.5)
    image = ui.screenshot()
    _save(image, "06_stopwatch_card")
    assert "Timeline" in " ".join(ui.window_stack())
