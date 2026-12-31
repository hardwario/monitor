# app/gui - the hwio-monitor desktop application (Qt Quick, ADR-0003, ADR-0018;
# plan/features/0004-m3-gui-shell.md).
#
# hwio_gui        static library with the QML module "HardwarioMonitor" (shell QML, components,
#                view models, workers), the embedded translations, fonts (ADR-0048, Git LFS) and
#                icons (ADR-0060); not a backend library (it uses QtQuick), so the ADR-0004 rule
#                does not apply to it.
# hwio-monitor    the executable: src/main.cpp, links the module's static plugin.
# tests/         tst_gui (Qt Quick Test) and hwio_gui_tests (GoogleTest view model tests).

find_package(Qt6 6.8 REQUIRED COMPONENTS Gui Network Qml Quick QuickControls2 QuickTest Test)
# Plan 0074 S3: the wizard 3D model view uses QRhi (<rhi/qrhi.h>, a Qt private API with limited
# compatibility guarantees; reviewed at every Qt upgrade). Qt 6.8 defines Qt6::GuiPrivate in the Gui
# package, Qt 6.9+ in its own package.
# The private API is used deliberately (plan 0074 risks): no CMake warning about it.
set(QT_NO_PRIVATE_MODULE_WARNING ON)
if(NOT TARGET Qt6::GuiPrivate)
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()

set(HWIO_GUI_QML_FILES
    qml/AlreadyRunningDialog.qml
    qml/Main.qml
    qml/Shortcuts.qml
    qml/Theme.qml
    qml/components/CheckList.qml
    qml/components/CommandBlock.qml
    qml/components/ConfirmDialog.qml
    qml/components/EmptyState.qml
    qml/components/ErrorPanel.qml
    qml/components/FocusRing.qml
    qml/components/HButton.qml
    qml/components/HComboBox.qml
    qml/components/HToolButton.qml
    qml/components/HToolTip.qml
    qml/components/Icon.qml
    qml/components/Illustration.qml
    qml/components/PhaseStepper.qml
    qml/components/ProbeList.qml
    qml/components/ShortcutsView.qml
    qml/components/StateDot.qml
    qml/components/StepSpinBox.qml
    qml/components/Toast.qml
    qml/components/ViewFrame.qml
    qml/components/WarningBanner.qml
    qml/components/WizardStepList.qml
    qml/components/WizardView.qml
    qml/console/Banners.qml
    qml/console/ConsoleRow.qml
    qml/console/ConsoleSearchBar.qml
    qml/console/ConsoleView.qml
    qml/console/DeviceInfoBar.qml
    qml/console/HistoryPopup.qml
    qml/console/ShellInput.qml
    qml/console/SuggestionList.qml
    qml/dialogs/ProbeFirmwareView.qml
    qml/dialogs/ReportView.qml
    qml/flash/FlashBar.qml
    qml/flash/FlashCard.qml
    qml/flash/KindCards.qml
    qml/flash/LrwUpdateStep.qml
    qml/flash/LteUpdateStep.qml
    qml/flash/MaintenanceSection.qml
    qml/flash/OptionsCard.qml
    qml/flash/ProgressCard.qml
    qml/flash/ResultCard.qml
    qml/flash/SourceCard.qml
    qml/mcp/ConsentWindow.qml
    qml/mcp/McpRailIndicator.qml
    qml/pages/ChooseDevicePage.qml
    qml/pages/ConsolePage.qml
    qml/pages/FlashPage.qml
    qml/pages/PlaceholderPage.qml
    qml/pages/SettingsPage.qml
    qml/remote/JoinView.qml
    qml/remote/RemoteBanner.qml
    qml/remote/RemoteFlashCard.qml
    qml/remote/RemoteSessionDialogs.qml
    qml/remote/ShareView.qml
    qml/settings/AboutSection.qml
    qml/settings/ExpertSection.qml
    qml/settings/GeneralSection.qml
    qml/settings/JLinkSection.qml
    qml/settings/McpSection.qml
    qml/settings/NrfUtilSection.qml
    qml/settings/RevealNote.qml
    qml/settings/SettingsGroup.qml
    qml/settings/SettingsNav.qml
    qml/settings/SettingsRow.qml
    qml/shell/AdvancedPopover.qml
    qml/shell/BleDeviceList.qml
    qml/shell/ContentViewHost.qml
    qml/shell/CrashNoticeBanner.qml
    qml/shell/UpdateBanner.qml
    qml/shell/DeviceBar.qml
    qml/shell/DeviceTabBar.qml
    qml/shell/HelpMenu.qml
    qml/components/ModeCards.qml
    qml/shell/NavRail.qml
    qml/shell/PageHost.qml
    qml/shell/PasskeyDialog.qml
    qml/settings/ConsoleSection.qml
    qml/shell/TabView.qml
    qml/wizard/FirmwareSourceStep.qml
    qml/wizard/FlashSummaryStep.qml
    qml/wizard/PhaseProgressStep.qml
    qml/wizard/ProbePickerStep.qml
    qml/wizard/SetupStep.qml
    qml/wizard/WizardErrorStep.qml)
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

file(GLOB HWIO_GUI_ICONS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/*.svg")
# Wizard illustration slots (ADR-0076, Git LFS): <slot>[-dark].svg / .png, and the translatable
# label overlays <slot>.labels.json (ADR-0489, plain Git). Plan 0074 S4: the 3D models
# assets/models/<device>.glb (Git LFS, ADR-0498) and the slots' view files <slot>.view.json.
file(GLOB HWIO_GUI_ILLUSTRATIONS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/wizard/*.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/wizard/*.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/wizard/*.labels.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/wizard/*.view.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/*.glb")

# Plan 0074 phase 2 (S2): the CPU side of the wizard 3D models - glTF loader (cgltf, the only
# user), view files and orbit camera maths. QtCore and QtGui (QImage, QMatrix4x4) only, no Qt Quick:
# the unit tests and the fuzz targets link it without the QML module.
add_library(hwio_gui_model3d STATIC
    src/model3d/gltf_model.cpp
    src/model3d/gltf_model.h
    src/model3d/model3d_log.cpp
    src/model3d/model3d_log.h
    src/model3d/orbit_camera.cpp
    src/model3d/orbit_camera.h
    src/model3d/view_scene.cpp
    src/model3d/view_scene.h
    src/model3d/view_spec.cpp
    src/model3d/view_spec.h)
hwio_apply_target_defaults(hwio_gui_model3d)
target_include_directories(hwio_gui_model3d PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(hwio_gui_model3d
    PUBLIC hwio::core Qt6::Core Qt6::Gui
    PRIVATE hwio::cgltf)

qt_add_library(hwio_gui STATIC)
hwio_apply_target_defaults(hwio_gui)
# The output directory ends in the module's target path so that qmllint and qmlls find it.
qt_add_qml_module(hwio_gui
    URI HardwarioMonitor
    VERSION 1.0
    OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/qml/HardwarioMonitor"
    QML_FILES ${HWIO_GUI_QML_FILES}
    RESOURCES ${HWIO_GUI_ICONS} ${HWIO_GUI_ILLUSTRATIONS}
    SOURCES
        src/fonts.cpp
        src/fonts.h
        src/gui_log.cpp
        src/gui_log.h
        src/install_paths.cpp
        src/install_paths.h
        src/language_manager.cpp
        src/language_manager.h
        src/model3d/model_view.cpp
        src/model3d/model_view.h
        src/mcp/activity_model.cpp
        src/mcp/activity_model.h
        src/mcp/client_name.cpp
        src/mcp/client_name.h
        src/mcp/client_snippets.cpp
        src/mcp/client_snippets.h
        src/mcp/consent_rules_model.cpp
        src/mcp/consent_rules_model.h
        src/mcp/consent_view_model.cpp
        src/mcp/consent_view_model.h
        src/mcp/gui_consent_broker.cpp
        src/mcp/gui_consent_broker.h
        src/mcp/gui_device_provider.cpp
        src/mcp/gui_device_provider.h
        src/mcp/gui_remote_device.cpp
        src/mcp/gui_remote_device.h
        src/mcp/mcp_controller.cpp
        src/mcp/mcp_controller.h
        src/mcp/mcp_registration.cpp
        src/mcp/mcp_registration.h
        src/pages/builtin_pages.cpp
        src/pages/builtin_pages.h
        src/pages/console_page.cpp
        src/pages/console_page.h
        src/pages/firmware_services.cpp
        src/pages/firmware_services.h
        src/pages/flash_settings_pages.cpp
        src/pages/flash_settings_pages.h
        src/pages/placeholder_view_model.cpp
        src/pages/placeholder_view_model.h
        src/platform.h
        src/quit_signals.cpp
        src/quit_signals.h
        src/settings_store.cpp
        src/settings_store.h
        src/single_instance.cpp
        src/single_instance.h
        src/startup_check.cpp
        src/startup_check.h
        src/system_preferences.cpp
        src/system_preferences.h
        src/update_service.cpp
        src/update_service.h
        src/viewmodels/app_view_model.cpp
        src/viewmodels/app_view_model.h
        src/viewmodels/ble_picker_view_model.cpp
        src/viewmodels/ble_picker_view_model.h
        src/viewmodels/connection_view_model.cpp
        src/viewmodels/connection_view_model.h
        src/viewmodels/console_line_model.cpp
        src/viewmodels/console_line_model.h
        src/viewmodels/console_settings.cpp
        src/viewmodels/console_settings.h
        src/viewmodels/console_view_model.cpp
        src/viewmodels/console_view_model.h
        src/viewmodels/dependency_status.cpp
        src/viewmodels/dependency_status.h
        src/viewmodels/device_tab_list_model.cpp
        src/viewmodels/device_tab_list_model.h
        src/viewmodels/device_tab_view_model.cpp
        src/viewmodels/device_tab_view_model.h
        src/viewmodels/error_info.cpp
        src/viewmodels/error_info.h
        src/viewmodels/find_filter_engine.cpp
        src/viewmodels/find_filter_engine.h
        src/viewmodels/firmware_source_view_model.cpp
        src/viewmodels/firmware_source_view_model.h
        src/viewmodels/flash_view_model.cpp
        src/viewmodels/flash_view_model.h
        src/viewmodels/history_store.cpp
        src/viewmodels/history_store.h
        src/viewmodels/licenses_model.cpp
        src/viewmodels/licenses_model.h
        src/viewmodels/page_list_model.cpp
        src/viewmodels/page_list_model.h
        src/viewmodels/page_registry.cpp
        src/viewmodels/page_registry.h
        src/viewmodels/probe_firmware_view_model.cpp
        src/viewmodels/probe_firmware_view_model.h
        src/viewmodels/probe_picker_view_model.cpp
        src/viewmodels/probe_picker_view_model.h
        src/viewmodels/remote_join_view_model.cpp
        src/viewmodels/remote_join_view_model.h
        src/viewmodels/remote_share_view_model.cpp
        src/viewmodels/remote_share_view_model.h
        src/viewmodels/recent_sources_model.cpp
        src/viewmodels/recent_sources_model.h
        src/viewmodels/settings_view_model.cpp
        src/viewmodels/settings_view_model.h
        src/viewmodels/shortcut_registry.cpp
        src/viewmodels/shortcut_registry.h
        src/viewmodels/ui_mode.cpp
        src/viewmodels/ui_mode.h
        src/viewmodels/ui_mode_controller.cpp
        src/viewmodels/ui_mode_controller.h
        src/viewmodels/update_view_model.cpp
        src/viewmodels/update_view_model.h
        src/wizard/check_list_model.cpp
        src/wizard/check_list_model.h
        src/wizard/connect_wizard.cpp
        src/wizard/connect_wizard.h
        src/wizard/diagnose_runner.cpp
        src/wizard/diagnose_runner.h
        src/wizard/flash_wizard.cpp
        src/wizard/flash_wizard.h
        src/wizard/lrw_update_wizard.cpp
        src/wizard/lrw_update_wizard.h
        src/wizard/lte_update_wizard.cpp
        src/wizard/lte_update_wizard.h
        src/wizard/probe_picker_step.cpp
        src/wizard/probe_picker_step.h
        src/wizard/report_view_model.cpp
        src/wizard/report_view_model.h
        src/wizard/setup_wizard.cpp
        src/wizard/setup_wizard.h
        src/wizard/troubleshooting_topics.cpp
        src/wizard/troubleshooting_topics.h
        src/wizard/troubleshooting_wizard.cpp
        src/wizard/troubleshooting_wizard.h
        src/wizard/wizard.cpp
        src/wizard/wizard.h
        src/wizard/wizard_launcher.cpp
        src/wizard/wizard_launcher.h
        src/wizard/wizard_registry.cpp
        src/wizard/wizard_registry.h
        src/wizard/wizard_view_model.cpp
        src/wizard/wizard_view_model.h
        src/workers/batch_runner.cpp
        src/workers/batch_runner.h
        src/workers/ble_service.cpp
        src/workers/ble_service.h
        src/workers/diag_worker.cpp
        src/workers/diag_worker.h
        src/workers/firmware_loader.cpp
        src/workers/firmware_loader.h
        src/workers/probe_firmware_worker.cpp
        src/workers/probe_firmware_worker.h
        src/workers/probe_scanner.cpp
        src/workers/probe_scanner.h
    OUTPUT_TARGETS _hwio_gui_qml_targets)
target_include_directories(hwio_gui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
# The generated QML type registration includes the view model headers by file name.
target_include_directories(hwio_gui PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/mcp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/model3d"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/pages"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/viewmodels"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/wizard"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/workers")
target_link_libraries(hwio_gui PUBLIC
    hwio_gui_model3d
    hwio::core
    hwio::device
    hwio::diag
    hwio::firmware
    hwio::mcp
    hwio::mcp_tools
    hwio::remote
    hwio::update
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2)
target_link_libraries(hwio_gui PRIVATE Qt6::GuiPrivate)
# Plan 0074 S3 (ADR-0497): the model shaders, baked at build time into :/hwio/shaders/*.qsb.
hwio_bake_shaders(hwio_gui
    PREFIX "/hwio/shaders"
    FILES shaders/model.vert shaders/model.frag)
# Plan 0016 C2: development builds show the licence files of the source and build trees in
# Settings > About when they are not installed (install_paths.cpp); packages use licenses/.
if(HWIO_PACKAGE_KIND STREQUAL "dev")
    target_compile_definitions(hwio_gui PRIVATE
        "HWIO_GUI_DEV_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
        "HWIO_GUI_DEV_BINARY_DIR=\"${PROJECT_BINARY_DIR}\"")
endif()
if(WIN32)
    target_compile_definitions(hwio_gui PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    # SetCurrentProcessExplicitAppUserModelID (shell32, a system library).
    target_sources(hwio_gui PRIVATE src/platform_win.cpp)
    target_link_libraries(hwio_gui PRIVATE shell32)
else()
    target_sources(hwio_gui PRIVATE src/platform_default.cpp)
endif()

# ADR-0044: Material, Dense variant (read by QQuickStyle from :/qtquickcontrols2.conf).
# ADR-0048: the bundled fonts (Git LFS) under :/fonts.
qt_add_resources(hwio_gui "hwio_gui_style"
    PREFIX "/"
    FILES qtquickcontrols2.conf
    OUTPUT_TARGETS _hwio_gui_style_targets)
qt_add_resources(hwio_gui "hwio_gui_fonts"
    PREFIX "/fonts"
    BASE "assets/fonts"
    FILES
        assets/fonts/Inter-Medium.ttf
        assets/fonts/Inter-Regular.ttf
        assets/fonts/Inter-SemiBold.ttf
        assets/fonts/JetBrainsMono-Bold.ttf
        assets/fonts/JetBrainsMono-Regular.ttf
    OUTPUT_TARGETS _hwio_gui_font_targets)
# Plan 0015 A3: the window icon (packaging/common/icons, generated by extract.sh, ADR-0272, Git LFS) under :/appicon.
qt_add_resources(hwio_gui "hwio_gui_app_icon"
    PREFIX "/appicon"
    BASE "${PROJECT_SOURCE_DIR}/packaging/common/icons"
    FILES
        "${PROJECT_SOURCE_DIR}/packaging/common/icons/hwio-monitor-16.png"
        "${PROJECT_SOURCE_DIR}/packaging/common/icons/hwio-monitor-32.png"
        "${PROJECT_SOURCE_DIR}/packaging/common/icons/hwio-monitor-48.png"
        "${PROJECT_SOURCE_DIR}/packaging/common/icons/hwio-monitor-64.png"
        "${PROJECT_SOURCE_DIR}/packaging/common/icons/hwio-monitor-128.png"
        "${PROJECT_SOURCE_DIR}/packaging/common/icons/hwio-monitor-256.png"
    OUTPUT_TARGETS _hwio_gui_app_icon_targets)
# Generated only: the qt_add_qml_module resource init objects and the resources above.
hwio_skip_linting(${_hwio_gui_qml_targets} ${_hwio_gui_style_targets} ${_hwio_gui_font_targets} ${_hwio_gui_app_icon_targets})
hwio_skip_linting_generated_sources(hwio_gui hwio_guiplugin)

qt_add_executable(hwio-monitor src/main.cpp)
# Plan 0015 A3: icon and VERSIONINFO (Windows), icon in the bundle (macOS).
if(WIN32)
    set(HWIO_RC_FILE_DESCRIPTION "HARDWARIO Monitor")
    set(HWIO_RC_INTERNAL_NAME "hwio-monitor")
    set(HWIO_RC_ORIGINAL_FILENAME "hwio-monitor.exe")
    configure_file("${PROJECT_SOURCE_DIR}/packaging/windows/version.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/hwio-monitor.rc" @ONLY)
    target_sources(hwio-monitor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/hwio-monitor.rc")
elseif(APPLE)
    set(_hwio_icns "${PROJECT_SOURCE_DIR}/packaging/common/icons/hwio-monitor.icns")
    target_sources(hwio-monitor PRIVATE "${_hwio_icns}")
    set_source_files_properties("${_hwio_icns}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()
hwio_apply_target_defaults(hwio-monitor)
target_link_libraries(hwio-monitor PRIVATE hwio_gui hwio_guiplugin)
set_target_properties(hwio-monitor PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.hardwario.monitor"
    MACOSX_BUNDLE_BUNDLE_NAME "HARDWARIO Monitor"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_ICON_FILE "hwio-monitor.icns"
    MACOSX_BUNDLE_COPYRIGHT "Copyright © HARDWARIO a.s."
    # ADR-0086: CMake's default keys + NSBluetoothAlwaysUsageDescription.
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist.in"
    # Qt is linked dynamically (ADR-0002), so Qt's own QML plugins are loaded at runtime and the
    # static-import scan is not needed; our own module's plugin is linked and imported explicitly.
    QT_QML_MODULE_NO_IMPORT_SCAN ON)

if(HWIO_BUILD_TESTS)
    add_subdirectory(tests)
endif()
# libFuzzer targets of the 3D model loaders (plan 0074 S2; only the linux-fuzz preset of ADR-0152).
if(HWIO_BUILD_FUZZERS)
    add_subdirectory(fuzz)
endif()
