cmake_minimum_required(VERSION 3.16)
# The wrappers take their bundle version from PROJECT_VERSION and the plug-in
# reports src/version.hpp, so read the header here and keep one source of
# truth.  A hard-coded project version left the AU/VST3 announcing the previous
# release after a bump, which is also what makes a host keep its cached copy.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/src/version.hpp" _suite_version_line
     REGEX "(kVersion[ \t]*=[ \t]*\"|_VERSION[ \t]+\")")
string(REGEX MATCH "([0-9]+)\\.([0-9]+)\\.([0-9]+)" _suite_version
       "${_suite_version_line}")
if(NOT _suite_version)
  message(FATAL_ERROR "could not read the version from src/version.hpp")
endif()
project(tune_lab VERSION ${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3} LANGUAGES CXX)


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
if(NOT APPLE)
  pkg_check_modules(LV2 REQUIRED IMPORTED_TARGET lv2)
endif()
pkg_check_modules(CAIRO REQUIRED IMPORTED_TARGET cairo)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
# The Linux editor hosts are X11; macOS builds the CLAP with a Cocoa view.
option(SUITE_NO_X11 "Skip X11 editor targets (portable subset)" OFF)
if(APPLE OR SUITE_NO_X11)
  set(SUITE_X11 OFF)
else()
  pkg_check_modules(X11 REQUIRED IMPORTED_TARGET x11)
  set(SUITE_X11 ON)
endif()
pkg_check_modules(RUBBERBAND REQUIRED IMPORTED_TARGET rubberband)

set(TUNE_UI_SOURCES src/ui/panel.cpp)

set(TUNE_RESOURCE_FILES
  "${CMAKE_SOURCE_DIR}/assets/fonts/Jost-ExtraBold.ttf"
  "${CMAKE_SOURCE_DIR}/assets/fonts/OFL.txt")

# ---------------------------------------------------------------------------
# CLAP plugin: one cairo editor (X11 on Linux, Cocoa on macOS).
# ---------------------------------------------------------------------------
if(APPLE)
enable_language(OBJCXX)
add_library(tune_lab MODULE
  src/clap/tune_lab_clap.cpp
  ${TUNE_UI_SOURCES}
  src/ui/cocoa_view.mm)
target_include_directories(tune_lab PRIVATE
  "${CMAKE_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/third_party/clap/include"
  ${CAIRO_INCLUDE_DIRS})
target_compile_definitions(tune_lab PRIVATE SUITE_MACOS_COCOA=1)
target_compile_options(tune_lab PRIVATE -fobjc-arc)
target_link_libraries(tune_lab PRIVATE
  PkgConfig::CAIRO PkgConfig::FREETYPE PkgConfig::RUBBERBAND
  "-framework Cocoa" "-framework CoreGraphics" "-framework QuartzCore"
  Threads::Threads ${CMAKE_DL_LIBS})
target_compile_features(tune_lab PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(tune_lab PRIVATE -Wall -Wextra -fvisibility=hidden)
endif()
set_target_properties(tune_lab PROPERTIES
  PREFIX ""
  OUTPUT_NAME "TuneLab"
  SUFFIX ".dylib"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/macos")

set(TUNE_CLAP_BUNDLE "${CMAKE_BINARY_DIR}/clap/TuneLab.clap")
find_program(DYLIBBUNDLER dylibbundler)
add_custom_target(tune_lab_bundle ALL
  COMMAND ${CMAKE_COMMAND} -E remove_directory "${TUNE_CLAP_BUNDLE}"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "${TUNE_CLAP_BUNDLE}/Contents/MacOS"
  COMMAND ${CMAKE_COMMAND} -E copy
          "$<TARGET_FILE:tune_lab>"
          "${TUNE_CLAP_BUNDLE}/Contents/MacOS/TuneLab"
  COMMAND ${CMAKE_COMMAND} -E copy
          "${CMAKE_SOURCE_DIR}/packaging/macos/Info.plist"
          "${TUNE_CLAP_BUNDLE}/Contents/Info.plist"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "${TUNE_CLAP_BUNDLE}/Contents/Resources/TuneLab.resources"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${TUNE_RESOURCE_FILES}
          "${TUNE_CLAP_BUNDLE}/Contents/Resources/TuneLab.resources/"
  DEPENDS tune_lab ${TUNE_RESOURCE_FILES})
if(DYLIBBUNDLER)
  add_custom_command(TARGET tune_lab_bundle POST_BUILD
    COMMAND "${DYLIBBUNDLER}" -od -b
            -x "${TUNE_CLAP_BUNDLE}/Contents/MacOS/TuneLab"
            -d "${TUNE_CLAP_BUNDLE}/Contents/Frameworks"
            -p "@loader_path/../Frameworks")
endif()
# The bundle only exists after the build; create the path so the install
# rule is valid at configure time.
file(MAKE_DIRECTORY "${TUNE_CLAP_BUNDLE}")
# ---------------------------------------------------------------------------
# VST3 and AUv2 projections of the same CLAP (clap-wrapper)
#
# Both wrappers load the .clap we just built from their own Contents/PlugIns,
# so the bundles stay self-contained: no copy of the plug-in has to be
# installed for the wrapper to work.
# ---------------------------------------------------------------------------
set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES ON)
add_subdirectory(third_party/clap-wrapper EXCLUDE_FROM_ALL)

set(TUNE_VST3_BUNDLE "${CMAKE_BINARY_DIR}/vst3/TuneLab.vst3")
set(TUNE_AUV2_BUNDLE "${CMAKE_BINARY_DIR}/au/TuneLab.component")

add_library(tune_lab_vst3 MODULE)
add_dependencies(tune_lab_vst3 tune_lab_bundle)
target_add_vst3_wrapper(TARGET tune_lab_vst3
  OUTPUT_NAME "TuneLab"
  BUNDLE_IDENTIFIER "com.tylorismusic.tunelab"
  BUNDLE_VERSION "${PROJECT_VERSION}"
  ASSET_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/vst3"
  MACOS_EMBEDDED_CLAP_LOCATION "${TUNE_CLAP_BUNDLE}")

add_library(tune_lab_auv2 MODULE)
add_dependencies(tune_lab_auv2 tune_lab_bundle)
target_add_auv2_wrapper(TARGET tune_lab_auv2
  OUTPUT_NAME "TuneLab"
  BUNDLE_IDENTIFIER "com.tylorismusic.tunelab"
  BUNDLE_VERSION "${PROJECT_VERSION}"
  MANUFACTURER_NAME "tylorismusic"
  MANUFACTURER_CODE "Tylr"
  SUBTYPE_CODE "TnLb"
  INSTRUMENT_TYPE "aufx"
  MACOS_EMBEDDED_CLAP_LOCATION "${TUNE_CLAP_BUNDLE}")
# The AUv2 build helper loads the CLAP bundle to read its metadata, and
# clap-wrapper only orders it after the CLAP library -- not after our bundle
# target, whose POST_BUILD runs dylibbundler over the same bundle.  Without
# this the helper can dlopen a bundle that is being rewritten (SIGSEGV).
add_dependencies(tune_lab_auv2-build-helper tune_lab_bundle)
set_target_properties(tune_lab_auv2 PROPERTIES
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/au")

# The wrapper generates Contents/Info.plist with its AudioComponents entry at
# build time and copies it PRE_BUILD, but CMake writes its own default bundle
# plist when the wrapper links -- and only then.  A build where the CLAP
# changed but the wrapper did not relink kept whatever plist happened to be
# there, which is how a component ends up registered nowhere.  An always-run
# target installs the generated plist after every build; the signing targets
# depend on it, so the signature covers it.
add_custom_target(tune_lab_auv2_plist ALL
  COMMAND ${CMAKE_COMMAND} -E copy
          "${CMAKE_BINARY_DIR}/tune_lab_auv2-build-helper-output/auv2_Info.plist"
          "$<TARGET_BUNDLE_DIR:tune_lab_auv2>/Contents/Info.plist"
  COMMENT "Installing the generated AUv2 Info.plist"
  DEPENDS tune_lab_auv2)

# Embedding the CLAP happens PRE_BUILD, which invalidates any signature the
# wrapper had, so re-sign the finished bundles.
find_program(CODESIGN codesign)
if(CODESIGN)
  add_custom_target(tune_lab_vst3_sign ALL
    COMMAND "${CODESIGN}" --force --deep --sign - "${TUNE_VST3_BUNDLE}"
    COMMENT "Ad-hoc signing ${TUNE_VST3_BUNDLE}"
    DEPENDS tune_lab_vst3
    VERBATIM)
  add_custom_target(tune_lab_auv2_sign ALL
    COMMAND "${CODESIGN}" --force --deep --sign - "${TUNE_AUV2_BUNDLE}"
    COMMENT "Ad-hoc signing ${TUNE_AUV2_BUNDLE}"
    DEPENDS tune_lab_auv2
    VERBATIM)
  add_dependencies(tune_lab_auv2_sign tune_lab_auv2_plist)

# clap-wrapper embeds the CLAP and reads its metadata in PRE_BUILD steps, and
# add_dependencies only *orders* the build -- it does not re-link the wrapper
# when the CLAP changes.  A build that changed only the CLAP therefore kept the
# previously embedded copy: the .clap was new but the AU/VST3 still loaded the
# old plug-in (and reported the old version).  Touching a source that both
# wrappers compile forces a re-link, which re-runs the embed and the metadata
# helper.  The cost is one small compile and link per build.
file(WRITE "${CMAKE_BINARY_DIR}/wrapper_stamp.cpp" "// wrapper build stamp\n")
add_custom_target(tune_lab_wrapper_stamp ALL
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_BINARY_DIR}/wrapper_stamp.cpp"
  COMMENT "Stamping the wrapper rebuild")
foreach(_wrapper tune_lab_vst3 tune_lab_auv2)
  target_sources(${_wrapper} PRIVATE "${CMAKE_BINARY_DIR}/wrapper_stamp.cpp")
  add_dependencies(${_wrapper} tune_lab_wrapper_stamp)
endforeach()
endif()

install(DIRECTORY "${TUNE_CLAP_BUNDLE}" DESTINATION "${CLAP_DIR}")
elseif(SUITE_X11)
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

add_custom_target(tune_lab_bundle ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/clap/TuneLab.resources"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${TUNE_RESOURCE_FILES}
          "${CMAKE_BINARY_DIR}/clap/TuneLab.resources/"
  DEPENDS tune_lab ${TUNE_RESOURCE_FILES})

install(TARGETS tune_lab LIBRARY DESTINATION "${CLAP_DIR}")
install(FILES ${TUNE_RESOURCE_FILES}
        DESTINATION "${CLAP_DIR}/TuneLab.resources")
endif()  # APPLE / SUITE_X11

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

# REAPER TCP/MCP embedded mini display: headless layout/paint/interaction
# checks plus the live CLAP extension through dlopen.
add_executable(tune_embedded_test test/test_embedded.cpp)
target_include_directories(tune_embedded_test PRIVATE
  "${CMAKE_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/third_party/clap/include")
target_link_libraries(tune_embedded_test PRIVATE
  PkgConfig::CAIRO PkgConfig::FREETYPE ${CMAKE_DL_LIBS})
target_compile_features(tune_embedded_test PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(tune_embedded_test PRIVATE -Wall -Wextra)
endif()
if(TARGET tune_lab_bundle)
  add_dependencies(tune_embedded_test tune_lab_bundle)
endif()
if(SUITE_X11)
  add_test(NAME tune_embedded
    COMMAND tune_embedded_test
            "${CMAKE_BINARY_DIR}/clap/TuneLab.clap"
            "${CMAKE_SOURCE_DIR}/assets/fonts")
else()
  add_test(NAME tune_embedded
    COMMAND tune_embedded_test "" "${CMAKE_SOURCE_DIR}/assets/fonts")
endif()

# ---------------------------------------------------------------------------
# LV2 build: same DSP and panel as the CLAP, exposed as an LV2 plugin + X11 UI.
# Linux only; macOS ships CLAP, VST3 and AU.
# ---------------------------------------------------------------------------
if(NOT APPLE)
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

if(SUITE_X11)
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
endif()  # SUITE_X11

install(TARGETS tune_lab_lv2 LIBRARY DESTINATION "${LV2_DIR}/tune-lab.lv2")
if(SUITE_X11)
  install(TARGETS tune_lab_lv2_ui
          LIBRARY DESTINATION "${LV2_DIR}/tune-lab.lv2")
endif()
install(FILES
  lv2/manifest.ttl
  lv2/tune_lab.ttl
  lv2/presets.ttl
  assets/fonts/Jost-ExtraBold.ttf
  assets/fonts/OFL.txt
  DESTINATION "${LV2_DIR}/tune-lab.lv2")
endif()  # NOT APPLE
