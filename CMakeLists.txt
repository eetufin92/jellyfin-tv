cmake_minimum_required(VERSION 3.21)
project(jellyfin-tv VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS
  Core
  Gui
  OpenGL
  Quick
  QuickControls2
  Network
  WebSockets
  Svg
)

if(ANDROID)
  set(LIBMPV_ROOT "" CACHE PATH "Path containing include/mpv/*.h and lib/<abi>/libmpv.so")
  find_path(LIBMPV_INCLUDE_DIR mpv/client.h
    PATHS "${LIBMPV_ROOT}/include"
    NO_DEFAULT_PATH
    NO_CMAKE_FIND_ROOT_PATH
    REQUIRED
  )
  find_library(LIBMPV_LIBRARY NAMES mpv
    PATHS "${LIBMPV_ROOT}/lib/${ANDROID_ABI}"
    NO_DEFAULT_PATH
    NO_CMAKE_FIND_ROOT_PATH
    REQUIRED
  )
  add_library(Libmpv::Libmpv SHARED IMPORTED)
  set_target_properties(Libmpv::Libmpv PROPERTIES
    IMPORTED_LOCATION "${LIBMPV_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${LIBMPV_INCLUDE_DIR}"
  )
endif()

set(MPVQT_SRC_DIR "" CACHE PATH "Optional path to MpvQt source directory")
set(MPVQT_GEN_DIR "" CACHE PATH "Optional path to generated MpvQt headers")
if(MPVQT_SRC_DIR AND MPVQT_GEN_DIR)
  add_library(MpvQt STATIC
    "${MPVQT_SRC_DIR}/src/mpvabstractitem.h"
    "${MPVQT_SRC_DIR}/src/mpvabstractitem_p.h"
    "${MPVQT_SRC_DIR}/src/mpvabstractitem.cpp"
    "${MPVQT_SRC_DIR}/src/mpvcontroller.h"
    "${MPVQT_SRC_DIR}/src/mpvcontroller_p.h"
    "${MPVQT_SRC_DIR}/src/mpvcontroller.cpp"
    "${MPVQT_SRC_DIR}/src/mpvrenderer.h"
    "${MPVQT_SRC_DIR}/src/mpvrenderer.cpp"
  )
  target_include_directories(MpvQt PUBLIC
    "${MPVQT_SRC_DIR}/src"
    "${MPVQT_GEN_DIR}"
    "${MPVQT_GEN_DIR}/MpvQt"
  )
  target_link_libraries(MpvQt PUBLIC Qt6::Quick Libmpv::Libmpv)
  add_library(MpvQt::MpvQt ALIAS MpvQt)
else()
  find_package(MpvQt REQUIRED)
endif()

set(APP_HEADERS
  src/core/AppConfig.hpp
  src/core/AppPaths.hpp
  src/core/ImageCache.hpp
  src/core/JellyfinClient.hpp
  src/player/PresetManager.hpp
  src/player/SegmentMatcher.hpp
  src/player/MpvPlayerItem.hpp
  src/player/PlaybackController.hpp
  src/system/AiModelManager.hpp
  src/system/DisplayModeController.hpp
  src/system/LosslessScalingController.hpp
)

set(APP_SOURCES
  src/main.cpp
  src/core/AppConfig.cpp
  src/core/ImageCache.cpp
  src/core/JellyfinClient.cpp
  src/player/PresetManager.cpp
  src/player/SegmentMatcher.cpp
  src/player/MpvPlayerItem.cpp
  src/player/PlaybackController.cpp
  src/system/AiModelManager.cpp
  src/system/DisplayModeController.cpp
  src/system/LosslessScalingController.cpp
)

if(ANDROID)
  list(APPEND APP_HEADERS src/player/AndroidFrameGenRenderer.hpp)
  list(APPEND APP_SOURCES src/player/AndroidFrameGenRenderer.cpp)
elseif(UNIX)
  find_package(Qt6 REQUIRED COMPONENTS DBus)
  list(APPEND APP_HEADERS src/system/MprisController.hpp)
  list(APPEND APP_SOURCES src/system/MprisController.cpp)
endif()

qt_add_executable(jellyfin-tv
  MANUAL_FINALIZATION
  ${APP_SOURCES}
  ${APP_HEADERS}
  resources.qrc
)

target_include_directories(jellyfin-tv PRIVATE src)

target_compile_definitions(jellyfin-tv PRIVATE
  JELLYFIN_TV_SHADER_DIR="/usr/local/share/jellyfin-tv/shaders"
)

target_link_libraries(jellyfin-tv PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::OpenGL
  Qt6::Quick
  Qt6::QuickControls2
  Qt6::Network
  Qt6::WebSockets
  Qt6::Svg
  MpvQt::MpvQt
  Libmpv::Libmpv
)

if(UNIX AND NOT ANDROID)
  target_link_libraries(jellyfin-tv PRIVATE Qt6::DBus)
endif()

if(ANDROID)
  set(_extra_libs "${LIBMPV_LIBRARY}")
  set(ANDROID_OPENSSL_DIR "" CACHE PATH "Optional path containing <abi>/libcrypto_3.so and <abi>/libssl_3.so")
  if(ANDROID_OPENSSL_DIR)
    foreach(_ssl_lib IN ITEMS libcrypto_3.so libssl_3.so)
      set(_ssl_path "${ANDROID_OPENSSL_DIR}/${ANDROID_ABI}/${_ssl_lib}")
      if(NOT EXISTS "${_ssl_path}")
        message(FATAL_ERROR "Missing Android OpenSSL library: ${_ssl_path}")
      endif()
      list(APPEND _extra_libs "${_ssl_path}")
    endforeach()
  endif()
  if(TARGET MpvQt::MpvQt)
    get_target_property(_mpvqt_type MpvQt::MpvQt TYPE)
    if(_mpvqt_type STREQUAL "SHARED_LIBRARY")
      get_target_property(_mpvqt_loc MpvQt::MpvQt IMPORTED_LOCATION_RELEASE)
      if(NOT _mpvqt_loc)
        get_target_property(_mpvqt_loc MpvQt::MpvQt IMPORTED_LOCATION)
      endif()
      if(_mpvqt_loc)
        list(APPEND _extra_libs "${_mpvqt_loc}")
      endif()
    endif()
  endif()

  set_target_properties(jellyfin-tv PROPERTIES
    QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
    QT_ANDROID_EXTRA_LIBS "${_extra_libs}"
    QT_QML_ROOT_PATH "${CMAKE_CURRENT_SOURCE_DIR}/qml"
    QT_ANDROID_MIN_SDK_VERSION "26"
    QT_ANDROID_TARGET_SDK_VERSION "34"
    QT_ANDROID_COMPILE_SDK_VERSION "34"
    QT_ANDROID_SDK_BUILD_TOOLS_REVISION "34.0.0"
  )
endif()

qt_finalize_target(jellyfin-tv)
