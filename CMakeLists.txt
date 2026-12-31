cmake_minimum_required(VERSION 3.22)
project(RLOverlay LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets WebSockets Sql Svg)
find_package(Lua 5.4 EXACT REQUIRED)
if(MSVC)
  add_compile_options(/utf-8)
endif()

add_library(keybindings STATIC src/bindings.cpp)
target_link_libraries(keybindings PUBLIC Qt6::Core)
add_library(overlay_widgets STATIC
  src/gamesetup.cpp src/setupview.cpp src/api.cpp src/events.cpp src/console.cpp src/layout.cpp src/platform.cpp
  src/plugins.cpp src/plugin.cpp src/widgetlayout.cpp src/option.cpp src/metrics.cpp)
target_include_directories(overlay_widgets PUBLIC src PRIVATE ${LUA_INCLUDE_DIR})
target_link_libraries(overlay_widgets PUBLIC keybindings Qt6::Sql Qt6::Widgets PRIVATE Qt6::Svg ${LUA_LIBRARIES})

qt_add_resources(overlay_widgets hudassets PREFIX "/" FILES
  fonts/FiraSansCondensed-HeavyItalic.ttf fonts/FiraSans-SemiBold.ttf assets/player-field.svg
  plugins/rivals/steam.svg plugins/rivals/epic.svg plugins/rivals/switch.svg
  plugins/rivals/xbox.svg plugins/rivals/playstation.svg)
add_library(overlay_app OBJECT src/main.cpp src/overlay.cpp src/commands.cpp
  src/monitors.cpp src/settings.cpp src/widgetpreview.cpp src/shortcutrecorder.cpp
  src/feed.cpp src/preview.cpp)
target_link_libraries(overlay_app PUBLIC overlay_widgets Qt6::WebSockets)
add_executable(rloverlay src/focus.cpp src/shortcuts.cpp)
target_link_libraries(rloverlay PRIVATE overlay_app)
if(WIN32)
  target_link_libraries(overlay_widgets PRIVATE user32 dwmapi)
  target_link_libraries(rloverlay PRIVATE user32)
else()
  find_package(LayerShellQt REQUIRED)
  if(LayerShellQt_VERSION VERSION_GREATER_EQUAL 6.6)
    target_compile_definitions(overlay_widgets PRIVATE HAVE_LAYER_SCREEN)
  endif()
  find_package(PkgConfig REQUIRED)
  enable_language(C)
  find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
  pkg_check_modules(SHORTCUTS REQUIRED IMPORTED_TARGET wayland-client libportal>=0.9)
  function(wayland_client_protocol name)
    set(xml ${CMAKE_CURRENT_SOURCE_DIR}/src/${name}.xml)
    add_custom_command(OUTPUT ${name}.h ${name}.c
      COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${name}.h
      COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${name}.c
      DEPENDS ${xml} VERBATIM)
  endfunction()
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
  target_link_libraries(waylandkeys PUBLIC keybindings Qt6::Widgets PRIVATE PkgConfig::SHORTCUTS)
  pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb xcb-keysyms)
  pkg_check_modules(PRESENT REQUIRED IMPORTED_TARGET xcb-present xcb)
  add_executable(rl-present tools/present.cpp)
  target_link_libraries(rl-present PRIVATE PkgConfig::PRESENT)
  target_link_libraries(overlay_widgets PRIVATE waylandkeys LayerShellQt::Interface PkgConfig::XCB)
  target_link_libraries(rloverlay PRIVATE waylandkeys PkgConfig::XCB)
endif()
include(CTest)
if(BUILD_TESTING)
  if(NOT WIN32)
    pkg_check_modules(WLSERVER REQUIRED IMPORTED_TARGET wayland-server)
    add_custom_command(OUTPUT hypr-shortcuts-server.h
      COMMAND ${WAYLAND_SCANNER} server-header ${CMAKE_CURRENT_SOURCE_DIR}/src/hypr-shortcuts.xml hypr-shortcuts-server.h
      DEPENDS src/hypr-shortcuts.xml VERBATIM)
    add_executable(shortcut_tests tests/waylandkeys.cpp hypr-shortcuts-server.h)
    target_include_directories(shortcut_tests PRIVATE src ${CMAKE_CURRENT_BINARY_DIR} ${LUA_INCLUDE_DIR})
    target_link_libraries(shortcut_tests PRIVATE waylandkeys PkgConfig::WLSERVER ${LUA_LIBRARIES})
    add_test(NAME wayland_shortcuts COMMAND shortcut_tests)
    add_test(NAME wayland_compositor COMMAND shortcut_tests --compositor)
    set_tests_properties(wayland_compositor PROPERTIES SKIP_RETURN_CODE 77)
    set_tests_properties(wayland_shortcuts wayland_compositor PROPERTIES TIMEOUT 10 ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1")
  endif()
  find_package(Qt6 REQUIRED COMPONENTS Test)
  foreach(name gamesetup layout console plugin plugins focus api events bindings sdk)
    add_executable(${name}_tests tests/${name}.cpp)
    target_link_libraries(${name}_tests PRIVATE overlay_widgets Qt6::Test)
    add_test(NAME ${name} COMMAND ${name}_tests)
    set_tests_properties(${name} PROPERTIES
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1"
      TIMEOUT 10)
  endforeach()
  target_sources(gamesetup_tests PRIVATE src/feed.cpp)
  target_link_libraries(gamesetup_tests PRIVATE Qt6::WebSockets)
  add_test(NAME game_reconnect COMMAND gamesetup_tests --socket)
  set_tests_properties(game_reconnect PROPERTIES SKIP_RETURN_CODE 77
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 12)
  add_executable(preview_tests tests/preview.cpp)
  target_link_libraries(preview_tests PRIVATE overlay_app Qt6::Test)
  add_test(NAME preview COMMAND preview_tests --mode dev --no-shortcuts --no-motion)
  set_tests_properties(preview PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
  add_executable(session_tests tests/session.cpp)
  target_link_libraries(session_tests PRIVATE overlay_app Qt6::Test)
  add_test(NAME session COMMAND session_tests --mode demo --console --profile balanced
    --layout-file ${CMAKE_CURRENT_BINARY_DIR}/test-session/layouts.json)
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
  add_executable(present_tests tests/present.cpp)
  add_test(NAME present_intervals COMMAND present_tests)
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  add_test(NAME benchmark COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/benchmark.py)
  add_test(NAME smoke COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/smoke.py $<TARGET_FILE:rloverlay>)
  set_tests_properties(smoke PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} TIMEOUT 25)
endif()
