/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/apps/system_app_ids.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/battery/battery_monitor.h>
#include <pebble/shell/system_app_state_machine.h>

// Stubs
/////////////////////////////////////////////////////////////////////////

static bool s_critical;
static bool s_low_power;

bool battery_monitor_critical_lockout(void) {
  return s_critical;
}

bool low_power_is_active(void) {
  return s_low_power;
}

uint32_t launcher_panic_get_current_error(void) {
  return 0;
}

bool recovery_first_use_is_complete(void) {
  return true;
}

#include <pebble/boot/bootbit.h>
bool bootbit_test(enum bootbit bit) {
  return false;
}

// Use this macro to define a PebbleProcessMd* getter function and an associated constant
// that it will return.
#define DEFINE_STUB_APP(FUNC_NAME, RESULT_VAL)                           \
  static const PebbleProcessMd *FUNC_NAME##_result = (void *)RESULT_VAL; \
  const PebbleProcessMd *FUNC_NAME(void) {                               \
    return FUNC_NAME##_result;                                           \
  }

DEFINE_STUB_APP(battery_critical_get_app_info, 1)
DEFINE_STUB_APP(low_power_face_get_app_info, 2)
DEFINE_STUB_APP(panic_app_get_app_info, 3)
DEFINE_STUB_APP(recovery_first_use_app_get_app_info, 4)
DEFINE_STUB_APP(launcher_menu_app_get_app_info, 5)

// Tests
/////////////////////////////////////////////////////////////////////////
PBL_TEST_SETUP(normal_system_app_state_machine) {
  s_critical = false;
  s_low_power = false;
}

PBL_TEST(normal_system_app_state_machine, simple) {
  const PebbleProcessMd *first_app = system_app_state_machine_system_start();
  pbl_test_assert(first_app == launcher_menu_app_get_app_info_result);
}

PBL_TEST(normal_system_app_state_machine, low_battery) {
  pbl_test_assert(system_app_state_machine_get_default_app() ==
                  launcher_menu_app_get_app_info_result);

  // A crashed or closed app is replaced by the low battery screens, not the launcher or watchface
  s_low_power = true;
  pbl_test_assert(system_app_state_machine_system_start() == low_power_face_get_app_info_result);
  pbl_test_assert(system_app_state_machine_get_default_app() == low_power_face_get_app_info_result);
  pbl_test_assert_eq(system_app_state_machine_get_last_registered_app(), APP_ID_LOW_POWER_FACE);

  s_critical = true;
  pbl_test_assert(system_app_state_machine_system_start() == battery_critical_get_app_info_result);
  pbl_test_assert(system_app_state_machine_get_default_app() ==
                  battery_critical_get_app_info_result);
}
