cmake_minimum_required(VERSION 3.21)
include(cmake/BuildVersion.cmake)
glint_read_version("${CMAKE_CURRENT_SOURCE_DIR}/VERSION" GLINT_BASE_VERSION)
project(Glint VERSION ${GLINT_BASE_VERSION} LANGUAGES C CXX)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

include(CTest)

option(GLINT_BUILD_TESTS "Build Glint core tests" ON)

add_library(glint_core STATIC src/core.cpp)
target_include_directories(glint_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(glint_core PUBLIC cxx_std_20)
if(MSVC)
  target_compile_options(glint_core PRIVATE /W4 /permissive- /EHsc /utf-8)
  target_compile_definitions(glint_core PRIVATE _CRT_SECURE_NO_WARNINGS=1)
  set_property(TARGET glint_core PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(glint_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(WIN32)
  add_library(glint_tab_history STATIC src/tab_history_storage.cpp third_party/sqlite/sqlite3.c)
  target_link_libraries(glint_tab_history PUBLIC glint_core)
  target_include_directories(glint_tab_history PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite)
  target_compile_features(glint_tab_history PUBLIC cxx_std_20)
  target_compile_definitions(glint_tab_history PRIVATE SQLITE_ENABLE_FTS5 SQLITE_THREADSAFE=1)
  if(MSVC)
    target_compile_options(glint_tab_history PRIVATE /W4 /permissive- /EHsc /utf-8)
    set_property(TARGET glint_tab_history PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  endif()
  add_library(glint_update STATIC src/update_feed.cpp src/update_install.cpp src/update_controller.cpp)
  target_include_directories(glint_update PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(glint_update PUBLIC glint_core winhttp bcrypt version advapi32 shell32 ole32)
  target_compile_features(glint_update PUBLIC cxx_std_20)
  target_compile_definitions(glint_update PRIVATE UNICODE _UNICODE NOMINMAX)
  if(MSVC)
    target_compile_options(glint_update PRIVATE /W4 /permissive- /EHsc /utf-8)
    set_property(TARGET glint_update PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  endif()
  add_executable(glint WIN32
    src/main.cpp
    src/win_app.cpp
    src/desktop_targets.cpp
    src/process_icons.cpp
    src/hotkey.cpp
    src/hotkey_window.cpp
    src/update_window.cpp
    src/upgrade_window.cpp
    src/upgrade_window.rc
    src/upgrade_guide.cpp
    src/win_common.cpp
    src/pipe_server.cpp
    src/native_host.cpp
    src/registration.cpp
    src/extension_identity.cpp
    src/setup_window.cpp
    src/extension_bundle.cpp
    src/browser_launch.cpp
    src/foreground_permission.cpp
    src/bridge_installation.cpp
    src/win_resources.rc
  )
  glint_add_build_version(glint)
  target_link_libraries(glint PRIVATE glint_core glint_update glint_tab_history user32 shell32 comctl32 advapi32 ole32 oleaut32 uiautomationcore dwmapi version bcrypt)
  target_include_directories(glint PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_compile_features(glint PRIVATE cxx_std_20)
  if(MSVC)
    target_compile_options(glint PRIVATE /W4 /permissive- /EHsc /utf-8 /DUNICODE /D_UNICODE)
    target_link_options(glint PRIVATE /MANIFEST:NO)
    set_property(TARGET glint PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  endif()
  set_target_properties(glint PROPERTIES OUTPUT_NAME "Glint")
endif()

if(GLINT_BUILD_TESTS)
  add_executable(glint_core_tests tests/test_core.cpp)
  target_link_libraries(glint_core_tests PRIVATE glint_core)
  target_compile_features(glint_core_tests PRIVATE cxx_std_20)
  if(MSVC)
    target_compile_options(glint_core_tests PRIVATE /utf-8 /UNDEBUG)
    set_property(TARGET glint_core_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  endif()
  add_test(NAME glint_core COMMAND glint_core_tests)

  add_executable(glint_setup_progress_tests tests/test_setup_progress.cpp)
  target_include_directories(glint_setup_progress_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(glint_setup_progress_tests PRIVATE glint_core)
  target_compile_features(glint_setup_progress_tests PRIVATE cxx_std_20)
  if(MSVC)
    target_compile_options(glint_setup_progress_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    set_property(TARGET glint_setup_progress_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  endif()
  add_test(NAME glint_setup_progress COMMAND glint_setup_progress_tests)

  if(WIN32)
    add_executable(glint_tab_history_tests tests/test_tab_history_storage.cpp)
    target_link_libraries(glint_tab_history_tests PRIVATE glint_tab_history)
    target_include_directories(glint_tab_history_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite)
    if(MSVC)
      target_compile_options(glint_tab_history_tests PRIVATE /W4 /permissive- /EHsc /utf-8 /UNDEBUG)
      set_property(TARGET glint_tab_history_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_tab_history COMMAND glint_tab_history_tests)
    add_executable(glint_process_icons_tests tests/test_process_icons.cpp src/process_icons.cpp)
    target_include_directories(glint_process_icons_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_process_icons_tests PRIVATE user32 gdi32 shell32 comctl32 ole32)
    target_compile_features(glint_process_icons_tests PRIVATE cxx_std_20)
    target_compile_definitions(glint_process_icons_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
      target_compile_options(glint_process_icons_tests PRIVATE /W4 /permissive- /EHsc /utf-8 /UNDEBUG)
      set_property(TARGET glint_process_icons_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_process_icons COMMAND glint_process_icons_tests)

    add_executable(glint_desktop_targets_tests
      tests/test_desktop_targets.cpp
      src/desktop_targets.cpp
    )
    target_include_directories(glint_desktop_targets_tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(glint_desktop_targets_tests PRIVATE
      glint_core user32 ole32 oleaut32 uiautomationcore dwmapi version)
    target_compile_features(glint_desktop_targets_tests PRIVATE cxx_std_20)
    target_compile_definitions(glint_desktop_targets_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
      target_compile_options(glint_desktop_targets_tests PRIVATE /W4 /permissive- /EHsc /utf-8 /UNDEBUG)
      set_property(TARGET glint_desktop_targets_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_desktop_targets COMMAND glint_desktop_targets_tests)
  endif()

  add_executable(glint_connection_overview_tests tests/test_connection_overview.cpp)
  target_include_directories(glint_connection_overview_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(glint_connection_overview_tests PRIVATE glint_core)
  target_compile_features(glint_connection_overview_tests PRIVATE cxx_std_20)
  if(MSVC)
    target_compile_options(glint_connection_overview_tests PRIVATE /W4 /permissive- /EHsc /utf-8 /UNDEBUG)
    set_property(TARGET glint_connection_overview_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  endif()
  add_test(NAME glint_connection_overview COMMAND glint_connection_overview_tests)

  if(WIN32)
    foreach(component IN ITEMS guide window)
      add_executable(glint_upgrade_${component}_tests tests/test_upgrade_${component}.cpp src/upgrade_guide.cpp)
      target_include_directories(glint_upgrade_${component}_tests PRIVATE src)
      target_link_libraries(glint_upgrade_${component}_tests PRIVATE glint_core)
      target_compile_definitions(glint_upgrade_${component}_tests PRIVATE UNICODE _UNICODE NOMINMAX)
      target_compile_options(glint_upgrade_${component}_tests PRIVATE /utf-8 /UNDEBUG)
      set_property(TARGET glint_upgrade_${component}_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endforeach()
    add_test(NAME glint_upgrade_guide COMMAND glint_upgrade_guide_tests)
    add_test(NAME glint_upgrade_window COMMAND glint_upgrade_window_tests)
    target_sources(glint_upgrade_window_tests PRIVATE src/upgrade_window.cpp src/upgrade_window.rc src/browser_launch.cpp)
    target_link_libraries(glint_upgrade_window_tests PRIVATE user32 gdi32 comctl32 shell32 advapi32)
    set_tests_properties(glint_upgrade_window PROPERTIES LABELS desktop)
    foreach(component IN ITEMS schedule feed install controller window)
      add_executable(glint_update_${component}_tests tests/test_update_${component}.cpp)
      target_link_libraries(glint_update_${component}_tests PRIVATE glint_update user32 comctl32 gdi32)
      target_compile_definitions(glint_update_${component}_tests PRIVATE UNICODE _UNICODE NOMINMAX)
      if(MSVC)
        target_compile_options(glint_update_${component}_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        set_property(TARGET glint_update_${component}_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
      endif()
    endforeach()
    target_sources(glint_update_window_tests PRIVATE src/update_window.cpp)
    add_dependencies(glint_update_feed_tests glint)
    add_test(NAME glint_update_schedule COMMAND glint_update_schedule_tests)
    add_test(NAME glint_update_feed COMMAND glint_update_feed_tests $<TARGET_FILE:glint>)
    add_test(NAME glint_update_install COMMAND glint_update_install_tests)
    add_test(NAME glint_update_controller COMMAND glint_update_controller_tests)
    add_test(NAME glint_update_window COMMAND glint_update_window_tests)
    set_tests_properties(glint_update_window PROPERTIES LABELS desktop)
    foreach(fixture IN ITEMS old new)
      if(fixture STREQUAL "old")
        set(GLINT_UPDATE_FIXTURE_PATCH 1)
      else()
        set(GLINT_UPDATE_FIXTURE_PATCH 2)
      endif()
      configure_file(tests/update_process_fixture.rc.in ${CMAKE_CURRENT_BINARY_DIR}/update_fixture_${fixture}.rc @ONLY)
      add_executable(glint_update_fixture_${fixture} tests/update_process_fixture.cpp
        ${CMAKE_CURRENT_BINARY_DIR}/update_fixture_${fixture}.rc)
      target_link_libraries(glint_update_fixture_${fixture} PRIVATE glint_update)
      target_compile_definitions(glint_update_fixture_${fixture} PRIVATE UNICODE _UNICODE NOMINMAX)
      if(MSVC)
        target_compile_options(glint_update_fixture_${fixture} PRIVATE /W4 /permissive- /EHsc /utf-8)
        set_property(TARGET glint_update_fixture_${fixture} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
      endif()
    endforeach()
    add_executable(glint_update_process_tests tests/test_update_process.cpp)
    target_link_libraries(glint_update_process_tests PRIVATE glint_update)
    target_compile_definitions(glint_update_process_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
      target_compile_options(glint_update_process_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_update_process_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_dependencies(glint_update_process_tests glint_update_fixture_old glint_update_fixture_new)
    add_test(NAME glint_update_process COMMAND glint_update_process_tests
      $<TARGET_FILE:glint_update_fixture_old> $<TARGET_FILE:glint_update_fixture_new>)
    add_executable(glint_language_tests tests/test_language.cpp)
    target_include_directories(glint_language_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_language_tests PRIVATE glint_core advapi32)
    target_compile_features(glint_language_tests PRIVATE cxx_std_20)
    if(MSVC)
      target_compile_options(glint_language_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_language_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_language COMMAND glint_language_tests)

    add_executable(glint_search_navigation_tests tests/test_search_navigation.cpp)
    target_include_directories(glint_search_navigation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(glint_search_navigation_tests PRIVATE user32 comctl32)
    target_compile_features(glint_search_navigation_tests PRIVATE cxx_std_20)
    target_compile_definitions(glint_search_navigation_tests PRIVATE UNICODE _UNICODE)
    if(MSVC)
      target_compile_options(glint_search_navigation_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_search_navigation_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_search_navigation COMMAND glint_search_navigation_tests)

    add_executable(glint_search_caption_tests tests/test_search_caption.cpp)
    target_include_directories(glint_search_caption_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_search_caption_tests PRIVATE user32 gdi32 comctl32 advapi32)
    target_compile_features(glint_search_caption_tests PRIVATE cxx_std_20)
    target_compile_definitions(glint_search_caption_tests PRIVATE UNICODE _UNICODE)
    if(MSVC)
      target_compile_options(glint_search_caption_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_search_caption_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_search_caption COMMAND glint_search_caption_tests)

    # The integration test includes win_app.cpp to exercise its real controls.
    # Reuse the application's other sources and generated version header without
    # creating a second version allocator or a separate production entry point.
    get_target_property(GLINT_SEARCH_WINDOW_TEST_SOURCES glint SOURCES)
    list(REMOVE_ITEM GLINT_SEARCH_WINDOW_TEST_SOURCES src/main.cpp src/win_app.cpp
      "${CMAKE_CURRENT_BINARY_DIR}/generated/$<CONFIG>/glint_version.rc")
    add_executable(glint_search_window_tests tests/test_search_window.cpp ${GLINT_SEARCH_WINDOW_TEST_SOURCES})
    add_dependencies(glint_search_window_tests glint)
    target_include_directories(glint_search_window_tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src "${CMAKE_CURRENT_BINARY_DIR}/generated/$<CONFIG>")
    target_link_libraries(glint_search_window_tests PRIVATE glint_core glint_update glint_tab_history
      user32 gdi32 shell32 comctl32 advapi32 ole32 oleaut32 uiautomationcore dwmapi version bcrypt)
    target_compile_features(glint_search_window_tests PRIVATE cxx_std_20)
    target_compile_definitions(glint_search_window_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
      target_compile_options(glint_search_window_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_search_window_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_search_window COMMAND glint_search_window_tests)

    add_executable(glint_hotkey_tests tests/test_hotkey.cpp src/hotkey.cpp)
    target_include_directories(glint_hotkey_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_hotkey_tests PRIVATE user32 advapi32)
    target_compile_features(glint_hotkey_tests PRIVATE cxx_std_20)
    target_compile_definitions(glint_hotkey_tests PRIVATE UNICODE _UNICODE)
    if(MSVC)
      target_compile_options(glint_hotkey_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_hotkey_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_hotkey COMMAND glint_hotkey_tests)

    add_executable(glint_hotkey_window_tests tests/test_hotkey_window.cpp src/hotkey_window.cpp src/hotkey.cpp)
    target_include_directories(glint_hotkey_window_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_hotkey_window_tests PRIVATE user32 gdi32 comctl32 advapi32)
    target_compile_features(glint_hotkey_window_tests PRIVATE cxx_std_20)
    target_compile_definitions(glint_hotkey_window_tests PRIVATE UNICODE _UNICODE)
    if(MSVC)
      target_compile_options(glint_hotkey_window_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_hotkey_window_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_hotkey_window COMMAND glint_hotkey_window_tests)

    add_executable(glint_pipe_server_tests tests/test_pipe_server.cpp src/pipe_server.cpp src/win_common.cpp src/foreground_permission.cpp src/bridge_installation.cpp)
    target_include_directories(glint_pipe_server_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_pipe_server_tests PRIVATE glint_core advapi32 user32 bcrypt)
    target_compile_features(glint_pipe_server_tests PRIVATE cxx_std_20)
    if(MSVC)
      target_compile_options(glint_pipe_server_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_pipe_server_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_pipe_server COMMAND glint_pipe_server_tests)

    add_executable(glint_foreground_permission_tests tests/test_foreground_permission.cpp src/foreground_permission.cpp src/bridge_installation.cpp src/win_common.cpp)
    target_include_directories(glint_foreground_permission_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_foreground_permission_tests PRIVATE glint_core user32 advapi32 bcrypt)
    target_compile_features(glint_foreground_permission_tests PRIVATE cxx_std_20)
    if(MSVC)
      target_compile_options(glint_foreground_permission_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_foreground_permission_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_foreground_permission COMMAND glint_foreground_permission_tests)

    add_executable(glint_native_host_tests tests/test_native_host.cpp src/native_host.cpp src/win_common.cpp)
    target_include_directories(glint_native_host_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_native_host_tests PRIVATE glint_core advapi32)
    target_compile_features(glint_native_host_tests PRIVATE cxx_std_20)
    if(MSVC)
      target_compile_options(glint_native_host_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_native_host_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_native_host COMMAND glint_native_host_tests)

    add_executable(glint_registration_tests tests/test_registration.cpp src/registration.cpp src/win_common.cpp src/extension_identity.cpp src/bridge_installation.cpp)
    target_include_directories(glint_registration_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_registration_tests PRIVATE glint_core advapi32 bcrypt)
    target_compile_features(glint_registration_tests PRIVATE cxx_std_20)
    if(MSVC)
      target_compile_options(glint_registration_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_registration_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_registration COMMAND glint_registration_tests)

    add_executable(glint_bridge_installation_tests tests/test_bridge_installation.cpp src/bridge_installation.cpp src/win_common.cpp)
    target_include_directories(glint_bridge_installation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_bridge_installation_tests PRIVATE glint_core advapi32 bcrypt)
    target_compile_features(glint_bridge_installation_tests PRIVATE cxx_std_20)
    if(MSVC)
      target_compile_options(glint_bridge_installation_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_bridge_installation_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_bridge_installation COMMAND glint_bridge_installation_tests)

    add_executable(glint_extension_identity_tests tests/test_extension_identity.cpp src/extension_identity.cpp)
    target_include_directories(glint_extension_identity_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_extension_identity_tests PRIVATE bcrypt)
    target_compile_features(glint_extension_identity_tests PRIVATE cxx_std_20)
    if(MSVC)
      target_compile_options(glint_extension_identity_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_extension_identity_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_extension_identity COMMAND glint_extension_identity_tests)

    add_executable(glint_extension_bundle_tests
      tests/test_extension_bundle.cpp
      src/extension_bundle.cpp
      src/extension_bundle_resources.rc
    )
    target_include_directories(glint_extension_bundle_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_extension_bundle_tests PRIVATE glint_core shell32 ole32)
    target_compile_features(glint_extension_bundle_tests PRIVATE cxx_std_20)
    if(MSVC)
      target_compile_options(glint_extension_bundle_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_extension_bundle_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_extension_bundle COMMAND glint_extension_bundle_tests)

    add_executable(glint_browser_launch_tests tests/test_browser_launch.cpp src/browser_launch.cpp)
    target_include_directories(glint_browser_launch_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_browser_launch_tests PRIVATE advapi32 shell32)
    target_compile_features(glint_browser_launch_tests PRIVATE cxx_std_20)
    if(MSVC)
      target_compile_options(glint_browser_launch_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_browser_launch_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_browser_launch COMMAND glint_browser_launch_tests)

    add_executable(glint_setup_window_tests
      tests/test_setup_window.cpp
      src/setup_window.cpp
      src/browser_launch.cpp
      src/registration.cpp
      src/bridge_installation.cpp
      src/extension_identity.cpp
      src/win_common.cpp
      src/extension_bundle.cpp
      src/extension_bundle_resources.rc
    )
    target_include_directories(glint_setup_window_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(glint_setup_window_tests PRIVATE glint_core user32 gdi32 shell32 comctl32 advapi32 ole32 bcrypt)
    target_compile_features(glint_setup_window_tests PRIVATE cxx_std_20)
    target_compile_definitions(glint_setup_window_tests PRIVATE UNICODE _UNICODE)
    if(MSVC)
      target_compile_options(glint_setup_window_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
      set_property(TARGET glint_setup_window_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME glint_setup_window COMMAND glint_setup_window_tests)
  endif()
endif()

# Keep a hung native test from consuming the entire CI job. Individual
# integration tests below retain their shorter timeout.
if(GLINT_BUILD_TESTS)
  get_property(GLINT_REGISTERED_TESTS DIRECTORY PROPERTY TESTS)
  if(GLINT_REGISTERED_TESTS)
    set_tests_properties(${GLINT_REGISTERED_TESTS} PROPERTIES TIMEOUT 120)
    if(WIN32)
      set_tests_properties(glint_pipe_server PROPERTIES TIMEOUT 20)
      set_tests_properties(glint_native_host PROPERTIES TIMEOUT 45)
      set_tests_properties(glint_update_process PROPERTIES TIMEOUT 180)
      # Desktop geometry, keyboard focus and global hotkeys are validated on
      # the developer desktop; CI excludes this label in its headless checks.
      set_tests_properties(glint_search_navigation glint_search_caption glint_search_window glint_hotkey glint_hotkey_window
        glint_setup_window PROPERTIES LABELS desktop)
    endif()
  endif()
endif()

if(WIN32)
  install(TARGETS glint RUNTIME DESTINATION .)
endif()
