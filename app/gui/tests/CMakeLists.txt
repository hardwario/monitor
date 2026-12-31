# Tests of app/gui (plan/features/0004-m3-gui-shell.md):
#   tst_gui        Qt Quick Test (tst_*.qml): components in light and dark, ErrorPanel, shell,
#                  shortcuts, layout at 960 x 600 and 1099 px in Czech; offscreen platform.
#   hwio_gui_tests  GoogleTest view model tests against the fake J-Link library (tests/fake_jlink).
# Both run under ASan/UBSan and TSan via the presets.

set(HWIO_GUI_TEST_SUPPORT
    support/fake_jlink_scenario.h
    support/test_page_view_model.cpp
    support/test_page_view_model.h
    support/test_wizard.cpp
    support/test_wizard.h)

# Plan 0074 P2: test-only illustration slots under the app's asset prefix (merged with the module's
# resources): "test-png" (<slot>.png, <slot>-dark.png and <slot>.svg; the PNG wins) and "test-svg"
# (SVG only); "test-png-2x" is 960 x 540, the size of the real pictures. Tiny solid images, not
# pictures; the PNGs are Git LFS like every *.png.
set(HWIO_GUI_TEST_ILLUSTRATIONS
    assets/wizard/test-png.png
    assets/wizard/test-png-dark.png
    assets/wizard/test-png-2x.png
    assets/wizard/test-png.svg
    assets/wizard/test-svg.svg)

qt_add_executable(tst_gui tst_gui.cpp ${HWIO_GUI_TEST_SUPPORT})
hwio_apply_target_defaults(tst_gui)
qt_add_resources(tst_gui "hwio_gui_test_illustrations"
    PREFIX "/qt/qml/HardwarioMonitor"
    FILES ${HWIO_GUI_TEST_ILLUSTRATIONS})
# Plan 0074 S4: a view file whose model does not exist (the render test's fallback) and one whose
# highlight is away from the centre (the render test for a flipped picture); tst_gui only,
# so that hwio_gui_tests sees just the app's model slots.
qt_add_resources(tst_gui "hwio_gui_test_models"
    PREFIX "/qt/qml/HardwarioMonitor"
    FILES
        assets/wizard/test-model-missing.view.json
        assets/wizard/test-model-offset.view.json)
target_include_directories(tst_gui PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    # hex_builder.h, zip_builder.h (plan 0006 test files)
    "${PROJECT_SOURCE_DIR}/libs/firmware/tests")
target_link_libraries(tst_gui PRIVATE hwio_gui hwio::core_test_support hwio_guiplugin hwio::miniz Qt6::QuickTest Qt6::QuickControls2
    hwio_remote_fake_relay) # plan 0044: the fake relay of tst_remote
target_compile_definitions(tst_gui PRIVATE
    "QUICK_TEST_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\""
    "HWIO_FAKE_JLINK_LIBRARY=\"$<TARGET_FILE:hwio_fake_jlink>\"")
add_dependencies(tst_gui hwio_fake_jlink)
# M5 (plan 0011 E1): the environment checks include `bluetooth`; the tests read the fake BLE
# backend instead of the machine's Bluetooth stack (HWIO_TEST_OVERRIDES builds, ADR-0127).
set(_hwio_gui_test_ble "")
set(_hwio_gui_unit_test_ble "")
if(HWIO_TEST_OVERRIDES)
    set(_hwio_gui_ble_scenario "${PROJECT_SOURCE_DIR}/tests/ble_scenarios/chester.json")
    set(_hwio_gui_test_ble ";HWIO_FAKE_BLE_SCENARIO=${_hwio_gui_ble_scenario}")
    # gtest_discover_tests() splits PROPERTIES at ';': one variable per property value.
    set(_hwio_gui_unit_test_ble
        ENVIRONMENT_MODIFICATION "HWIO_FAKE_BLE_SCENARIO=set:${_hwio_gui_ble_scenario}")
endif()

set_target_properties(tst_gui PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    AUTOMOC ON
    QT_QML_MODULE_NO_IMPORT_SCAN ON)
# One process per test file: every file creates its own main window and QML engine (several
# engines in one process leave QML binding memory behind that LeakSanitizer reports).
file(GLOB _hwio_gui_qml_tests RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tst_*.qml")
foreach(_test IN LISTS _hwio_gui_qml_tests)
    cmake_path(GET _test STEM _name)
    # tst_update (plan 0016) and tst_flash (the designated LTE firmware, 0021) download through
    # QNetworkAccessManager: left out under ThreadSanitizer like the unit tests below (Qt's HTTP
    # thread is uninstrumented; plan/features/0003, review R11). They were reported once plan 0020
    # hid the glib wakeup fd that used to order the two threads.
    if("thread" IN_LIST HWIO_SANITIZERS AND _name MATCHES "^tst_(update|flash)$")
        continue()
    endif()
    # tst_update needs HWIO_UPDATE_URL, honoured only with HWIO_TEST_OVERRIDES (not in Release
    # builds); without it the check would ask the real GitHub API.
    # tst_ble (plan 0012) needs the fake BLE API, also a HWIO_TEST_OVERRIDES-only switch (ADR-0087);
    # without it the shell talks to the runner's real Bluetooth stack.
    # tst_remote (plan 0044): the fake relay is plain http on loopback, accepted only by test
    # builds; without it the GUI would fall back to the real relay.
    if(NOT HWIO_TEST_OVERRIDES AND _name MATCHES "^tst_(update|ble|remote)$")
        continue()
    endif()
    # Plan 0074 S3: ModelView's QML API on the software backend (it must emit failed()); S4: the
    # wizards' illustrations fall back to the pictures there.
    set(_hwio_gui_test_backend "")
    if(_name MATCHES "^tst_(model_view|wizard|connect_wizard)$")
        set(_hwio_gui_test_backend ";QT_QUICK_BACKEND=software")
    elseif(_name STREQUAL "tst_model_view_faults")
        # The render path without a GPU: QRhi's Null backend (every call succeeds, draws nothing).
        set(_hwio_gui_test_backend ";QT_QUICK_BACKEND=rhi;QSG_RHI_BACKEND=null")
    endif()
    add_test(NAME "tst_gui.${_name}"
        COMMAND tst_gui -input "${CMAKE_CURRENT_SOURCE_DIR}/${_test}")
    set_tests_properties("tst_gui.${_name}" PROPERTIES
        LABELS "qml"
        # No desktop input-method plugin (IBus over D-Bus) in tests: it starts uninstrumented Qt
        # threads that TSan reports. Older Qt reads QT_IM_MODULE, newer Qt QT_IM_MODULES.
        # QT_FORCE_STDERR_LOGGING: on Windows Qt Test's plain logger otherwise writes only to the
        # debugger output (OutputDebugString), so a failing test showed no Qt Test log in ctest.
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1;QT_IM_MODULE=none;QT_IM_MODULES=none;TSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tools/sanitizers/tsan-qml.supp:halt_on_error=1:second_deadlock_stack=1${_hwio_gui_test_ble}${_hwio_gui_test_backend}")
endforeach()

# Plan 0074 S3: ModelView drawing needs a hardware graphics API, which the offscreen platform does
# not give in CI. Only the CI job "linux-render" turns this on and runs `ctest -L render` under
# xvfb with Mesa llvmpipe (X11, OpenGL); HWIO_TEST_REQUIRE_RHI=1 makes the test fail instead of
# skipping when Qt Quick falls back to the software backend there.
option(HWIO_GUI_RENDER_TESTS "Register the GUI render tests (need an X11 display with OpenGL)" OFF)
if(HWIO_GUI_RENDER_TESTS)
    # S4: tst_illustration_render, the wizard illustration with the model.
    # tst_model_view_faults: the Null backend test above, on a real driver.
    foreach(_test IN ITEMS render/tst_model_view_render render/tst_illustration_render
            tst_model_view_faults)
        cmake_path(GET _test FILENAME _name)
        add_test(NAME "tst_gui.render.${_name}"
            COMMAND tst_gui -input "${CMAKE_CURRENT_SOURCE_DIR}/${_test}.qml")
        set_tests_properties("tst_gui.render.${_name}" PROPERTIES
            LABELS "qml;render"
            ENVIRONMENT "QT_QPA_PLATFORM=xcb;QSG_RHI_BACKEND=opengl;HWIO_TEST_REQUIRE_RHI=1;QT_FORCE_STDERR_LOGGING=1;QT_IM_MODULE=none;QT_IM_MODULES=none;TSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tools/sanitizers/tsan-qml.supp:halt_on_error=1:second_deadlock_stack=1${_hwio_gui_test_ble}")
    endforeach()
endif()

add_executable(hwio_gui_tests
    model3d/glb_builder.h
    model3d/glb_seeds.h
    model3d/gltf_model_test.cpp
    model3d/orbit_camera_test.cpp
    model3d/view_scene_test.cpp
    model3d/view_spec_test.cpp
    viewmodels/app_view_model_test.cpp
    viewmodels/ble_gui_test.cpp
    viewmodels/connection_view_model_test.cpp
    viewmodels/console_line_model_test.cpp
    viewmodels/console_view_model_test.cpp
    viewmodels/device_tab_view_model_test.cpp
    viewmodels/error_info_test.cpp
    viewmodels/find_filter_engine_test.cpp
    viewmodels/flash_view_model_test.cpp
    viewmodels/gui_test_support.h
    viewmodels/install_paths_test.cpp
    viewmodels/main.cpp
    viewmodels/mcp_controller_test.cpp
    viewmodels/mcp_gui_test_support.h
    viewmodels/mcp_models_test.cpp
    viewmodels/mcp_provider_test.cpp
    viewmodels/mcp_remote_test.cpp
    viewmodels/page_registry_test.cpp
    viewmodels/probe_firmware_view_model_test.cpp
    viewmodels/probe_picker_test.cpp
    viewmodels/settings_store_test.cpp
    viewmodels/settings_view_model_test.cpp
    viewmodels/shortcut_registry_test.cpp
    viewmodels/single_instance_helper.h
    viewmodels/single_instance_test.cpp
    viewmodels/ui_mode_controller_test.cpp
    viewmodels/update_service_test.cpp
    viewmodels/wizard_test.cpp
    wizard/connect_wizard_test.cpp
    wizard/flash_wizard_test.cpp
    wizard/setup_wizard_test.cpp
    wizard/troubleshooting_wizard_test.cpp
    wizard/wizard_coverage_test.cpp
    ${HWIO_GUI_TEST_SUPPORT})
hwio_apply_target_defaults(hwio_gui_tests)
qt_add_resources(hwio_gui_tests "hwio_gui_test_illustrations"
    PREFIX "/qt/qml/HardwarioMonitor"
    FILES ${HWIO_GUI_TEST_ILLUSTRATIONS})
target_include_directories(hwio_gui_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/viewmodels"
    "${PROJECT_SOURCE_DIR}/libs/device/tests"
    # mcp_test_support.h (plan 0014 tests: RecordingReplyChannel)
    "${PROJECT_SOURCE_DIR}/libs/mcp/tests"
    # hex_builder.h, zip_builder.h, http_fixture.h (plan 0006 tests)
    "${PROJECT_SOURCE_DIR}/libs/firmware/tests"
    # fake_console.h (plan 0062: the in-process customer's Monitor of mcp_remote_test)
    "${PROJECT_SOURCE_DIR}/libs/remote/tests")
target_link_libraries(hwio_gui_tests PRIVATE hwio_gui hwio::core_test_support hwio::miniz Qt6::Test
    GTest::gmock hwio_remote_fake_relay) # plan 0062: the fake relay of mcp_remote_test
target_compile_definitions(hwio_gui_tests PRIVATE
    "HWIO_FAKE_JLINK_LIBRARY=\"$<TARGET_FILE:hwio_fake_jlink>\""
    "HWIO_FAKE_JLINK_INCOMPLETE_LIBRARY=\"$<TARGET_FILE:hwio_fake_jlink_incomplete>\""
    "HWIO_FAKE_NRFUTIL=\"$<TARGET_FILE:hwio_fake_nrfutil>\""
    "HWIO_BLE_SCENARIOS_DIR=\"${PROJECT_SOURCE_DIR}/tests/ble_scenarios\""
    # Plan 0074 S2: the real 3D model and view files (not in the resources before S4).
    "HWIO_GUI_ASSETS_DIR=\"${PROJECT_SOURCE_DIR}/app/gui/assets\"")
# HWIO_CATALOG_URL is honoured only with HWIO_TEST_OVERRIDES (not in Release builds).
target_compile_definitions(hwio_gui_tests PRIVATE ${HWIO_TEST_OVERRIDES_DEFINE})
set_target_properties(hwio_gui_tests PROPERTIES AUTOMOC ON)
add_dependencies(hwio_gui_tests hwio_fake_jlink hwio_fake_jlink_incomplete hwio_fake_nrfutil)
# Under ThreadSanitizer the tests that download through QNetworkAccessManager (the catalog, the
# update check of plan 0016, the designated LoRaWAN firmware of plan 0040) are left out, as in
# libs/firmware/tests (Qt's HTTP thread is uninstrumented; plan/features/0003, review R11).
# The three download tests of plan 0040 B4 were added to the list with the user's approval (2026-11-23).
set(_hwio_gui_test_filter "")
if("thread" IN_LIST HWIO_SANITIZERS)
    set(_hwio_gui_test_filter TEST_FILTER "-FlashTest.CatalogDownloadAndErrors:FlashTest.DesignatedLteFirmware:LrwFlashTest.FlashingTheDesignatedFirmwareRunsTheGuidedWizard:LrwFlashTest.SwitchingTheCardKeepsThePreparedFirmware:LrwFlashTest.ARunningDownloadSurvivesACardSwitch:LrwFlashTest.ACacheHitIsNotShownAsADownload:FlashTest.RemoteLteUpdateQuestionsGoToSupport:FlashTest.CatalogInfoOfAnId:FlashTest.ACatalogDownloadWaitsForTheLookup:FlashTest.RecentCatalogEntriesShowTheirNames:UpdateTest.AutomaticCheckShowsTheBannerAndStoresTheResult:UpdateTest.NoAutomaticCheckBeforeTheIntervalOrInDevelopmentBuilds:UpdateTest.DownloadOpensTheReleasePage:UpdateTest.SkippedVersionIsNotAnnouncedAgainButManualChecksIgnoreIt:UpdateTest.LaterHidesTheBanner:UpdateTest.UpToDate:UpdateTest.FailuresAreShownOnlyForManualChecks")
endif()
gtest_discover_tests(hwio_gui_tests
    DISCOVERY_TIMEOUT 60
    ${_hwio_gui_test_filter}
    PROPERTIES
        LABELS "unit"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_IM_MODULE=none;QT_IM_MODULES=none"
        ${_hwio_gui_unit_test_ble})

# Console HIL (plan/features/0005-m3-console.md): skipped unless HWIO_HIL=1 and HWIO_HIL_SN is set
# (a CHESTER with the RTT shell on that J-Link probe). Label "hil" like tests/integration.
add_executable(hwio_gui_hil_tests
    console_hil_test.cpp
    viewmodels/gui_test_support.h
    viewmodels/main.cpp
    viewmodels/single_instance_helper.h
    ${HWIO_GUI_TEST_SUPPORT})
hwio_apply_target_defaults(hwio_gui_hil_tests)
target_include_directories(hwio_gui_hil_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/viewmodels")
target_link_libraries(hwio_gui_hil_tests PRIVATE hwio_gui hwio::core_test_support Qt6::Test GTest::gmock)
target_compile_definitions(hwio_gui_hil_tests PRIVATE
    "HWIO_FAKE_JLINK_LIBRARY=\"$<TARGET_FILE:hwio_fake_jlink>\"")
set_target_properties(hwio_gui_hil_tests PROPERTIES AUTOMOC ON)
gtest_discover_tests(hwio_gui_hil_tests
    DISCOVERY_TIMEOUT 60
    PROPERTIES
        LABELS "hil"
        TIMEOUT 300
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_IM_MODULE=none;QT_IM_MODULES=none")
