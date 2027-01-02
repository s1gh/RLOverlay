cmake_minimum_required(VERSION 3.22)
project(RLOverlay VERSION 0.1.22 LANGUAGES CXX)
find_package(ZLIB REQUIRED)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets WebSockets Sql Svg Concurrent)
find_package(Lua 5.4 EXACT REQUIRED)
if(MSVC)
  add_compile_options(/utf-8)
endif()

add_library(keybindings STATIC src/bindings.cpp)
target_link_libraries(keybindings PUBLIC Qt6::Core)
add_library(overlay_widgets STATIC
  src/applog.cpp src/gamesetup.cpp src/setupview.cpp src/api.cpp src/events.cpp src/console.cpp src/consolecommands.cpp src/layout.cpp src/layoutstore.cpp src/platform.cpp
  src/motion.cpp src/chat.cpp src/plugins.cpp src/bingotile.cpp src/plugin.cpp src/manifest.cpp src/overview.cpp src/package.cpp src/installedplugins.cpp src/luabindings.cpp src/widgetrenderer.cpp src/widgetlayout.cpp src/option.cpp src/metrics.cpp)
target_include_directories(overlay_widgets PUBLIC src PRIVATE ${LUA_INCLUDE_DIR})
target_link_libraries(overlay_widgets PUBLIC keybindings Qt6::Sql Qt6::Widgets PRIVATE Qt6::Svg Qt6::Concurrent ZLIB::ZLIB ${LUA_LIBRARIES})

file(GLOB release_notes CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "docs/changelog/*.md")
qt_add_resources(overlay_widgets hudassets PREFIX "/" FILES
  ${release_notes}
  sdk/plugin.schema.json assets/chat.svg plugins/bingo/cup.svg plugins/bingo/shield.svg
  fonts/FiraSansCondensed-HeavyItalic.ttf fonts/FiraSans-SemiBold.ttf assets/player-field.svg assets/hud-pitch.svg assets/player-stadium.png assets/night-match.png
  assets/platforms/steam.svg assets/platforms/epic.svg assets/platforms/switch.svg
  assets/platforms/xbox.svg assets/platforms/playstation.svg)
add_library(overlay_app OBJECT src/main.cpp src/overlay.cpp src/launcher.cpp src/dispatch.cpp src/boostmonitor.cpp src/eventtrace.cpp src/commands.cpp
  src/monitors.cpp src/settings.cpp src/settingscontrols.cpp src/settingsplayer.cpp
  src/settingsplugins.cpp src/overviewform.cpp src/updates.cpp src/settingsupdates.cpp src/settingsinput.cpp src/widgetpreview.cpp src/shortcutrecorder.cpp
  src/feed.cpp src/preview.cpp src/scenarios.cpp src/bingo.cpp src/settingsbingo.cpp)
target_link_libraries(overlay_app PUBLIC overlay_widgets Qt6::WebSockets PRIVATE Qt6::Svg)
target_compile_definitions(overlay_app PRIVATE RLO_VERSION="${PROJECT_VERSION}")
add_executable(rloverlay src/focus.cpp src/shortcuts.cpp)
target_link_libraries(rloverlay PRIVATE overlay_app)
option(BUILD_CHAT_PROBE "Build the standalone typing test" OFF)
if(BUILD_CHAT_PROBE)
  add_executable(rl-chat-probe tools/chat_probe.cpp src/focus.cpp src/shortcuts.cpp)
  target_link_libraries(rl-chat-probe PRIVATE Qt6::Widgets keybindings Qt6::Network)
  target_include_directories(rl-chat-probe PRIVATE src)
endif()
if(WIN32)
  set_target_properties(rloverlay PROPERTIES WIN32_EXECUTABLE TRUE)
  target_sources(rloverlay PRIVATE packaging/windows.rc)
  target_include_directories(rloverlay PRIVATE packaging)
  qt_add_resources(overlay_widgets appicon PREFIX "/" FILES packaging/rloverlay.ico)
  if(VCPKG_TARGET_TRIPLET STREQUAL "x64-windows")
    # vcpkg handles DLLs from its own tree. A separately installed Qt kit
    # needs windeployqt to copy its libraries as well as runtime plugins.
    find_package(unofficial-sqlite3 CONFIG REQUIRED)
    cmake_path(IS_PREFIX VCPKG_INSTALLED_DIR "${Qt6_DIR}" NORMALIZE qt_from_vcpkg)
    set(qt_deploy_options)
    if(qt_from_vcpkg)
      list(APPEND qt_deploy_options --no-libraries)
    endif()
    add_custom_command(TARGET rloverlay POST_BUILD
      COMMAND Qt6::windeployqt ${qt_deploy_options} --no-translations --no-compiler-runtime
        --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler
        --include-plugins qoffscreen "$<TARGET_FILE:rloverlay>"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:unofficial::sqlite3::sqlite3>"
        "$<TARGET_FILE_DIR:rloverlay>"
      COMMENT "Deploying Qt plugins and SQLite for Windows"
      VERBATIM)
  endif()
  if(BUILD_CHAT_PROBE)
    target_link_libraries(rl-chat-probe PRIVATE user32 dwmapi)
  endif()
  target_link_libraries(overlay_widgets PRIVATE user32 dwmapi)
  target_link_libraries(rloverlay PRIVATE user32 dwmapi)
else()
  qt_add_resources(overlay_widgets appicon PREFIX "/" FILES packaging/rloverlay.svg)
  find_package(LayerShellQt REQUIRED)
  if(LayerShellQt_VERSION VERSION_GREATER_EQUAL 6.6)
    target_compile_definitions(overlay_widgets PRIVATE HAVE_LAYER_SCREEN)
  endif()
  find_package(PkgConfig REQUIRED)
  enable_language(C)
  find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
  pkg_check_modules(SHORTCUTS REQUIRED IMPORTED_TARGET wayland-client libportal>=0.11)
  function(wayland_client_protocol name)
    set(xml ${CMAKE_CURRENT_SOURCE_DIR}/src/${name}.xml)
    add_custom_command(OUTPUT ${name}.h ${name}.c
      COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${name}.h
      COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${name}.c
      DEPENDS ${xml} VERBATIM)
  endfunction()
  pkg_check_modules(XKB REQUIRED IMPORTED_TARGET xkbcommon)
  wayland_client_protocol(virtual-keyboard)
  add_library(chat_keyboard STATIC virtual-keyboard.h virtual-keyboard.c)
  target_include_directories(chat_keyboard PUBLIC ${CMAKE_CURRENT_BINARY_DIR})
  target_link_libraries(chat_keyboard PUBLIC PkgConfig::SHORTCUTS PkgConfig::XKB)
  pkg_check_modules(XTEST IMPORTED_TARGET xcb-xtest xkbcommon-x11)
  if(XTEST_FOUND)
    target_compile_definitions(chat_keyboard PUBLIC HAVE_XTEST)
    target_link_libraries(chat_keyboard PUBLIC PkgConfig::XTEST)
  endif()
  target_link_libraries(overlay_widgets PRIVATE chat_keyboard)
  if(BUILD_CHAT_PROBE)
    target_sources(rl-chat-probe PRIVATE src/waylandfocus.cpp toplevel.h toplevel.c)
    target_link_libraries(rl-chat-probe PRIVATE chat_keyboard waylandkeys PkgConfig::XCB)
  endif()
  wayland_client_protocol(hypr-shortcuts)
  wayland_client_protocol(toplevel)
  target_sources(rloverlay PRIVATE src/waylandfocus.cpp toplevel.h toplevel.c)
  target_include_directories(rloverlay PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
  target_link_libraries(rloverlay PRIVATE PkgConfig::SHORTCUTS)
  find_package(KWayland QUIET)
  if(TARGET Plasma::KWaylandClient)
    target_link_libraries(rloverlay PRIVATE Plasma::KWaylandClient)
    target_compile_definitions(rloverlay PRIVATE HAVE_KWAYLAND)
  endif()
  add_library(waylandkeys STATIC src/waylandkeys.cpp hypr-shortcuts.h hypr-shortcuts.c)
  target_include_directories(waylandkeys PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
  target_compile_definitions(waylandkeys PRIVATE QT_NO_KEYWORDS)
  target_link_libraries(waylandkeys PUBLIC keybindings Qt6::Widgets PRIVATE Qt6::Network PkgConfig::SHORTCUTS)
  pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb xcb-keysyms)
  pkg_check_modules(PRESENT REQUIRED IMPORTED_TARGET xcb-present xcb)
  add_executable(rl-present tools/present.cpp)
  target_link_libraries(rl-present PRIVATE PkgConfig::PRESENT)
  target_link_libraries(overlay_widgets PRIVATE waylandkeys LayerShellQt::Interface PkgConfig::XCB)
  target_link_libraries(rloverlay PRIVATE waylandkeys PkgConfig::XCB)
endif()
# Only build trees get this marker. Installed copies use their own data directory.
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:rloverlay>/rloverlay.source"
  CONTENT "${CMAKE_CURRENT_SOURCE_DIR}/plugins")
include(cmake/Install.cmake)
include(CTest)
if(BUILD_TESTING)
  if(NOT WIN32)
    pkg_check_modules(WLSERVER REQUIRED IMPORTED_TARGET wayland-server)
    add_custom_command(OUTPUT hypr-shortcuts-server.h
      COMMAND ${WAYLAND_SCANNER} server-header ${CMAKE_CURRENT_SOURCE_DIR}/src/hypr-shortcuts.xml hypr-shortcuts-server.h
      DEPENDS src/hypr-shortcuts.xml VERBATIM)
    add_executable(shortcut_tests tests/waylandkeys.cpp hypr-shortcuts-server.h)
    target_include_directories(shortcut_tests PRIVATE src ${CMAKE_CURRENT_BINARY_DIR} ${LUA_INCLUDE_DIR})
    target_link_libraries(shortcut_tests PRIVATE waylandkeys Qt6::Network PkgConfig::WLSERVER ${LUA_LIBRARIES})
    add_test(NAME wayland_shortcuts COMMAND shortcut_tests)
    add_test(NAME wayland_compositor COMMAND shortcut_tests --compositor)
    set_tests_properties(wayland_compositor PROPERTIES SKIP_RETURN_CODE 77)
    set_tests_properties(wayland_shortcuts wayland_compositor PROPERTIES TIMEOUT 10 ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1")
  endif()
  find_package(Qt6 REQUIRED COMPONENTS Test)
  foreach(name chat gamesetup applog layout console plugin plugins overview focus api events bindings sdk bingo)
    add_executable(${name}_tests tests/${name}.cpp)
    target_link_libraries(${name}_tests PRIVATE overlay_widgets Qt6::Test)
    add_test(NAME ${name} COMMAND ${name}_tests)
    set_tests_properties(${name} PROPERTIES
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1"
      TIMEOUT 10)
  endforeach()
  add_test(NAME applog_verbose COMMAND applog_tests --verbose)
  # Bundled plugin manifests are checked against the running Core version.
  foreach(name plugin plugins overview sdk bingo)
    target_compile_definitions(${name}_tests PRIVATE RLO_VERSION="${PROJECT_VERSION}")
  endforeach()
  target_sources(overview_tests PRIVATE src/overviewform.cpp src/settingscontrols.cpp)
  target_link_libraries(overview_tests PRIVATE Qt6::Svg)
  target_sources(bingo_tests PRIVATE src/bingo.cpp)
  target_link_libraries(bingo_tests PRIVATE Qt6::WebSockets)
  if(NOT WIN32)
    target_link_libraries(chat_tests PRIVATE chat_keyboard)
  endif()
  target_sources(gamesetup_tests PRIVATE src/feed.cpp)
  target_link_libraries(gamesetup_tests PRIVATE Qt6::WebSockets)
  add_test(NAME game_reconnect COMMAND gamesetup_tests --socket)
  set_tests_properties(game_reconnect PROPERTIES SKIP_RETURN_CODE 77
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 12)
  if(WIN32)
    add_test(NAME game_retry COMMAND gamesetup_tests --retry)
    set_tests_properties(game_retry PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 15
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1"
      FAIL_REGULAR_EXPRESSION "wildcard call disconnects from destroyed signal of QTcpSocket")
  endif()
  add_executable(preview_tests tests/preview.cpp)
  target_link_libraries(preview_tests PRIVATE overlay_app Qt6::Test)
  add_test(NAME preview COMMAND preview_tests --mode dev --plugins plugins --no-shortcuts --no-motion)
  set_tests_properties(preview PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
  add_executable(session_tests tests/session.cpp)
  target_link_libraries(session_tests PRIVATE overlay_app Qt6::Test)
  # Exercise automatic onboarding with a saved connection and no player.
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/test-onboarding/game.json"
    CONTENT "{\"seen\":true,\"port\":49211}\n")
  add_test(NAME player_onboarding COMMAND session_tests --no-shortcuts
    --plugin-store ${CMAKE_CURRENT_BINARY_DIR}/test-onboarding/plugins
    --layout-file ${CMAKE_CURRENT_BINARY_DIR}/test-onboarding/layouts.json)
  set_tests_properties(player_onboarding PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;TEST_ONBOARDING=1" TIMEOUT 10)
  add_test(NAME desktop_launcher COMMAND session_tests --setup --no-shortcuts
    --plugin-store ${CMAKE_CURRENT_BINARY_DIR}/test-launcher/plugins
    --layout-file ${CMAKE_CURRENT_BINARY_DIR}/test-launcher/layouts.json)
  set_tests_properties(desktop_launcher PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;TEST_LAUNCHER=1" TIMEOUT 10)
  add_test(NAME session COMMAND session_tests --mode demo --console --profile balanced
    --layout-file ${CMAKE_CURRENT_BINARY_DIR}/test-session/layouts.json)
  if(NOT WIN32)
    add_test(NAME chat_settings COMMAND session_tests --settings --duration 3
      --layout-file ${CMAKE_CURRENT_BINARY_DIR}/test-chat/layouts.json)
    set_tests_properties(chat_settings PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen;TEST_CHAT=1;XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-chat/data" TIMEOUT 8)
  endif()
  add_test(NAME player_setup COMMAND session_tests --mode demo --settings
    --layout-file ${CMAKE_CURRENT_BINARY_DIR}/test-setup/layouts.json)
  add_test(NAME player_notice COMMAND session_tests --settings --duration 5000
    --replay tests/player-setup.jsonl --layout-file ${CMAKE_CURRENT_BINARY_DIR}/test-notice/layouts.json)
  set_tests_properties(session player_setup player_notice PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 10)
  # Plugin preferences live beside the layout. Parallel tests must not share them.
  foreach(test follow_monitor pinned_monitor)
    configure_file(tests/display-layouts.json test-${test}/layouts.json COPYONLY)
    set(pin)
    if(test STREQUAL "pinned_monitor")
      set(pin --monitor Main)
    endif()
    add_test(NAME ${test} COMMAND session_tests --mode demo --console --no-motion
      --layout-file ${CMAKE_CURRENT_BINARY_DIR}/test-${test}/layouts.json ${pin})
    set_tests_properties(${test} PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen:configfile=tests/displays.json;TEST_TWO_MONITORS=1" TIMEOUT 10)
  endforeach()
  add_executable(distribution_tests tests/distribution.cpp src/updates.cpp)
  target_link_libraries(distribution_tests PRIVATE overlay_widgets Qt6::Network)
  add_test(NAME distribution COMMAND distribution_tests)
  set_tests_properties(distribution PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1" TIMEOUT 20)
  add_executable(present_tests tests/present.cpp)
  add_test(NAME present_intervals COMMAND present_tests)
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  add_test(NAME registry COMMAND Python3::Interpreter -m unittest discover -s tests -p test_registry.py)
  set_tests_properties(registry PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} TIMEOUT 10)
  add_test(NAME benchmark COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/benchmark.py)
  add_test(NAME validate_plugins COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/validate_plugins.py $<TARGET_FILE:rloverlay>)
  set_tests_properties(validate_plugins PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} TIMEOUT 30)
  add_test(NAME packages COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/packages.py $<TARGET_FILE:rloverlay>)
  set_tests_properties(packages PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} TIMEOUT 35)
  add_test(NAME event_trace COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/event_trace.py $<TARGET_FILE:rloverlay>)
  add_test(NAME smoke COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/smoke.py $<TARGET_FILE:rloverlay>)
  set_tests_properties(smoke PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} TIMEOUT 25)
endif()
