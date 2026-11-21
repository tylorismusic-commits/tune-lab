cmake_minimum_required(VERSION 3.16)
project(tune_lab VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
include(GNUInstallDirs)

# Shared header-only DSP (ADAA, biquad, envelope, oversampling, dynamics).
set(HEARTH_DSP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/hearth-dsp"
    CACHE PATH "Path to the hearth-dsp checkout")
if(NOT EXISTS "${HEARTH_DSP_DIR}/include/hdsp/hdsp.hpp")
  message(FATAL_ERROR "hearth-dsp not found at ${HEARTH_DSP_DIR}")
endif()
include_directories("${HEARTH_DSP_DIR}/include")

enable_testing()

set(CLAP_DIR "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}/clap"
    CACHE PATH "Directory where CLAP bundles are installed")
# The LV2 default search path does not include ~/.local/lib/lv2, so the
# prefix-relative default is only correct for system installs.  For a
# per-user install pass -DLV2_DIR=~/.lv2.
set(LV2_DIR "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}/lv2"
    CACHE PATH "Directory where the LV2 bundle is installed")

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(LV2 REQUIRED IMPORTED_TARGET lv2)
pkg_check_modules(CAIRO REQUIRED IMPORTED_TARGET cairo)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
pkg_check_modules(X11 REQUIRED IMPORTED_TARGET x11)
pkg_check_modules(RUBBERBAND REQUIRED IMPORTED_TARGET rubberband)

set(TUNE_UI_SOURCES src/ui/panel.cpp)

# ---------------------------------------------------------------------------
# CLAP plugin: three pages, one X11/Cairo editor.
# ---------------------------------------------------------------------------
add_library(tune_lab MODULE
  src/clap/tune_lab_clap.cpp
  ${TUNE_UI_SOURCES})
target_include_directories(tune_lab PRIVATE
  "${CMAKE_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/third_party/clap/include")
target_link_libraries(tune_lab PRIVATE
  PkgConfig::CAIRO PkgConfig::FREETYPE PkgConfig::X11 PkgConfig::RUBBERBAND
  Threads::Threads ${CMAKE_DL_LIBS})
target_compile_features(tune_lab PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(tune_lab PRIVATE -Wall -Wextra -fvisibility=hidden)
endif()
set_target_properties(tune_lab PROPERTIES
  PREFIX ""
  OUTPUT_NAME "TuneLab"
  SUFFIX ".clap"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/clap")

set(TUNE_RESOURCE_FILES
  "${CMAKE_SOURCE_DIR}/assets/fonts/Jost-ExtraBold.ttf"
  "${CMAKE_SOURCE_DIR}/assets/fonts/OFL.txt")

add_custom_target(tune_lab_bundle ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/clap/TuneLab.resources"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${TUNE_RESOURCE_FILES}
          "${CMAKE_BINARY_DIR}/clap/TuneLab.resources/"
  DEPENDS tune_lab ${TUNE_RESOURCE_FILES})

install(TARGETS tune_lab LIBRARY DESTINATION "${CLAP_DIR}")
install(FILES ${TUNE_RESOURCE_FILES}
        DESTINATION "${CLAP_DIR}/TuneLab.resources")

# ---------------------------------------------------------------------------
# Tests and tools
# ---------------------------------------------------------------------------
add_executable(tune_dsp_test test/test_dsp.cpp)
target_include_directories(tune_dsp_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(tune_dsp_test PRIVATE PkgConfig::RUBBERBAND)
target_compile_features(tune_dsp_test PRIVATE cxx_std_17)
add_test(NAME tune_dsp COMMAND tune_dsp_test)

add_executable(tune_panel_test test/test_panel.cpp ${TUNE_UI_SOURCES})
target_include_directories(tune_panel_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(tune_panel_test PRIVATE PkgConfig::CAIRO PkgConfig::FREETYPE)
target_compile_features(tune_panel_test PRIVATE cxx_std_17)
add_test(NAME tune_panel COMMAND tune_panel_test)

add_executable(tune_ui_preview test/ui_preview.cpp ${TUNE_UI_SOURCES})
target_include_directories(tune_ui_preview PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(tune_ui_preview PRIVATE PkgConfig::CAIRO PkgConfig::FREETYPE)
target_compile_features(tune_ui_preview PRIVATE cxx_std_17)

# ---------------------------------------------------------------------------
# LV2 build: same DSP and panel as the CLAP, exposed as an LV2 plugin + X11 UI.
# ---------------------------------------------------------------------------
pkg_check_modules(LILV QUIET IMPORTED_TARGET lilv-0)

set(LV2_BUNDLE_DIR "${CMAKE_BINARY_DIR}/lv2/tune-lab.lv2")

add_library(tune_lab_lv2 MODULE src/tune_lab_lv2.cpp)
target_include_directories(tune_lab_lv2 PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(tune_lab_lv2 PRIVATE PkgConfig::LV2 PkgConfig::RUBBERBAND)
target_compile_features(tune_lab_lv2 PRIVATE cxx_std_17)
set_target_properties(tune_lab_lv2 PROPERTIES
  PREFIX ""
  OUTPUT_NAME "tune_lab"
  LIBRARY_OUTPUT_DIRECTORY "${LV2_BUNDLE_DIR}")

add_library(tune_lab_lv2_ui MODULE src/ui/lv2_ui.cpp ${TUNE_UI_SOURCES})
target_include_directories(tune_lab_lv2_ui PRIVATE
  "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/third_party/clap/include")
target_link_libraries(tune_lab_lv2_ui PRIVATE
  PkgConfig::CAIRO PkgConfig::FREETYPE PkgConfig::X11
  PkgConfig::LV2 Threads::Threads)
target_compile_features(tune_lab_lv2_ui PRIVATE cxx_std_17)
set_target_properties(tune_lab_lv2_ui PROPERTIES
  PREFIX ""
  OUTPUT_NAME "tune_lab_ui"
  LIBRARY_OUTPUT_DIRECTORY "${LV2_BUNDLE_DIR}")

add_custom_target(tune_lab_lv2_bundle ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${LV2_BUNDLE_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/lv2/manifest.ttl"
          "${CMAKE_SOURCE_DIR}/lv2/tune_lab.ttl"
          "${CMAKE_SOURCE_DIR}/lv2/presets.ttl"
          "${CMAKE_SOURCE_DIR}/assets/fonts/Jost-ExtraBold.ttf"
          "${CMAKE_SOURCE_DIR}/assets/fonts/OFL.txt"
          "${LV2_BUNDLE_DIR}/"
  DEPENDS tune_lab_lv2 tune_lab_lv2_ui)

# Release tarball: both bundles, ready to drop into ~/.lv2 and ~/.clap.
add_custom_target(dist
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/dist"
  COMMAND ${CMAKE_COMMAND} -E tar czf
          "${CMAKE_BINARY_DIR}/dist/tune-lab-${PROJECT_VERSION}-linux-x86_64.tar.gz"
          lv2/tune-lab.lv2 clap/TuneLab.clap clap/TuneLab.resources
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  DEPENDS tune_lab_lv2_bundle tune_lab_bundle
  COMMENT "Packing tune-lab-${PROJECT_VERSION}")

install(TARGETS tune_lab_lv2 tune_lab_lv2_ui
        LIBRARY DESTINATION "${LV2_DIR}/tune-lab.lv2")
install(FILES
  lv2/manifest.ttl
  lv2/tune_lab.ttl
  lv2/presets.ttl
  assets/fonts/Jost-ExtraBold.ttf
  assets/fonts/OFL.txt
  DESTINATION "${LV2_DIR}/tune-lab.lv2")

