cmake_minimum_required(VERSION 3.22)
project(Creator VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Concurrent)
find_package(Mlt7 CONFIG REQUIRED COMPONENTS avformat)
find_package(SDL2 CONFIG REQUIRED)
find_package(OpenSSL 3 REQUIRED)
set(APP "Creator")
add_executable(editor MACOSX_BUNDLE WIN32
  src/main.cpp src/project.cpp src/engine.cpp src/registration.cpp src/editor.cpp src/timeline.cpp tests/selftest.cpp tests/interactions.cpp)
target_include_directories(editor PRIVATE src)
target_link_libraries(editor PRIVATE Qt6::Widgets Qt6::Concurrent Mlt7::mlt++ SDL2::SDL2 OpenSSL::Crypto)
target_compile_definitions(editor PRIVATE SDL_MAIN_HANDLED)
qt_add_resources(editor branding PREFIX "/" BASE assets FILES assets/style.qss assets/status402-logo.png assets/icon.png assets/issuer.pem)
set_target_properties(editor PROPERTIES OUTPUT_NAME "${APP}" MACOSX_BUNDLE_BUNDLE_NAME "${APP}"
  MACOSX_BUNDLE_GUI_IDENTIFIER io.status402.video.creator
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}" MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
  MACOSX_BUNDLE_ICON_FILE icon.icns)
if(APPLE)
  # Finder launches don't inherit the terminal's Homebrew or SDK search path.
  find_program(FFMPEG_BIN NAMES ffmpeg HINTS "${PROJECT_SOURCE_DIR}/.sdk/bin" REQUIRED)
  if(NOT EXISTS "${FFMPEG_BIN}" OR IS_DIRECTORY "${FFMPEG_BIN}")
    message(FATAL_ERROR "Set FFMPEG_BIN to the FFmpeg executable. Missing: ${FFMPEG_BIN}")
  endif()
  # Also repair existing bundles when the editor is already up to date.
  add_custom_target(bundle_ffmpeg
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:editor>"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${FFMPEG_BIN}" "$<TARGET_FILE_DIR:editor>/ffmpeg"
    COMMENT "Bundling FFmpeg with Creator"
    VERBATIM)
  add_dependencies(editor bundle_ffmpeg)
  target_sources(editor PRIVATE assets/icon.icns)
  set_source_files_properties(assets/icon.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_property(TARGET editor APPEND PROPERTY BUILD_RPATH "@executable_path/../Frameworks")
endif()
if(WIN32)
  target_compile_definitions(editor PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  if(MSVC)
    target_compile_options(editor PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8>")
  endif()
  target_include_directories(editor PRIVATE assets)
  target_sources(editor PRIVATE assets/icon.rc)
endif()
include(CTest)
if(BUILD_TESTING)
  add_test(NAME editor_checks COMMAND editor --self-test)
  add_test(NAME editor_integration COMMAND editor --self-test --fixture --project "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixture/Alpine journal.cutfield")
  set_tests_properties(editor_checks editor_integration PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;SDL_AUDIODRIVER=dummy" TIMEOUT 120)
  if(APPLE)
    # A system FFmpeg must not hide a missing bundled encoder.
    set_property(TEST editor_integration APPEND PROPERTY ENVIRONMENT "PATH=/usr/bin:/bin:/usr/sbin:/sbin")
  endif()
endif()
