cmake_minimum_required(VERSION 3.22)
project(studiocam-obs LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Local extracted -dev sysroot (when system -dev packages aren't installed globally)
set(LOCAL_DEPS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.deps/root")

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)

# Locate OBS Studio headers & libraries (/usr/local from OBS 33.0.3 build)
find_path(OBS_INCLUDE_DIR obs.h PATHS /usr/local/include/obs /usr/include/obs REQUIRED)
find_library(OBS_LIB NAMES obs libobs.so.30 PATHS /usr/local/lib/x86_64-linux-gnu /usr/lib/x86_64-linux-gnu REQUIRED)
find_library(OBS_FRONTEND_LIB NAMES obs-frontend-api libobs-frontend-api.so.30 PATHS /usr/local/lib/x86_64-linux-gnu /usr/lib/x86_64-linux-gnu REQUIRED)

# Headers from local .deps or system
set(DEPS_INCLUDES
    "${LOCAL_DEPS_ROOT}/usr/include"
    "${LOCAL_DEPS_ROOT}/usr/include/x86_64-linux-gnu"
    "${LOCAL_DEPS_ROOT}/usr/include/x86_64-linux-gnu/qt6"
    "${LOCAL_DEPS_ROOT}/usr/include/x86_64-linux-gnu/qt6/QtMultimedia"
)

# Resolve runtime shared libraries directly (works without global -dev .so symlinks)
find_library(QT6_MULTIMEDIA_LIB NAMES Qt6Multimedia libQt6Multimedia.so.6 PATHS /usr/lib/x86_64-linux-gnu /usr/local/lib REQUIRED)
find_library(AVCODEC_LIB NAMES avcodec libavcodec.so.62 PATHS /usr/lib/x86_64-linux-gnu /usr/local/lib REQUIRED)
find_library(AVUTIL_LIB NAMES avutil libavutil.so.60 PATHS /usr/lib/x86_64-linux-gnu /usr/local/lib REQUIRED)
find_library(SWSCALE_LIB NAMES swscale libswscale.so.9 PATHS /usr/lib/x86_64-linux-gnu /usr/local/lib REQUIRED)
find_library(OPUS_LIB NAMES opus libopus.so.0 PATHS /usr/lib/x86_64-linux-gnu /usr/local/lib REQUIRED)
find_library(USBMUXD_LIB NAMES usbmuxd-2.0 libusbmuxd-2.0.so.7 PATHS /usr/lib/x86_64-linux-gnu /usr/local/lib REQUIRED)
find_library(IMOBILEDEV_LIB NAMES imobiledevice-1.0 libimobiledevice-1.0.so.6 PATHS /usr/lib/x86_64-linux-gnu /usr/local/lib REQUIRED)

add_library(studiocam-obs MODULE
    src/plugin_studiocam.cpp
    src/source.cc
    src/ffmpeg_decode.cc
    src/net.cc
    src/proxy.cc
    src/device_discovery.cc
    src/mdns_discovery.cc
    src/sys/unix/cmd.cc
    src/sys/unix/util.cc
    src/source/studiocam_source.cpp
    src/effects/studiocam_filter.cpp
    src/hub/tally_engine.cpp
    src/hub/camera_hub.cpp
    src/intercom/intercom_engine.cpp
    src/ui/studiocam_dock.cpp
)

target_compile_definitions(studiocam-obs PRIVATE ENABLE_GUI=1)

target_include_directories(studiocam-obs PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared-protocol/include"
    "${OBS_INCLUDE_DIR}"
    ${DEPS_INCLUDES}
)

target_link_libraries(studiocam-obs PRIVATE
    "${OBS_LIB}"
    "${OBS_FRONTEND_LIB}"
    Qt6::Widgets
    Qt6::Network
    "${QT6_MULTIMEDIA_LIB}"
    "${AVCODEC_LIB}"
    "${AVUTIL_LIB}"
    "${SWSCALE_LIB}"
    "${OPUS_LIB}"
    "${USBMUXD_LIB}"
    "${IMOBILEDEV_LIB}"
    dl
    pthread
)

set_target_properties(studiocam-obs PROPERTIES PREFIX "")

# Unit tests (protocol + hub/tally helpers)
enable_testing()
add_executable(test_proto ../shared-protocol/tests/test_proto.cpp)
target_include_directories(test_proto PRIVATE ../shared-protocol/include)
add_test(NAME test_proto COMMAND test_proto)
