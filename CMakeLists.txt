cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" OFF)
option(ENABLE_QT "Use Qt functionality" OFF)

include(compilerconfig)
include(defaults)
include(helpers)

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

if(ENABLE_FRONTEND_API)
  find_package(obs-frontend-api REQUIRED)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
endif()

if(ENABLE_QT)
  find_package(Qt6 COMPONENTS Widgets Core Svg)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets Qt6::Svg)
  target_compile_options(
    ${CMAKE_PROJECT_NAME}
    PRIVATE $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
  )
  set_target_properties(
    ${CMAKE_PROJECT_NAME}
    PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
  )
endif()

target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
    src/audio-watch.cpp
    src/audio-watch.hpp
    src/chapters.cpp
    src/chapters.hpp
    src/church-style.cpp
    src/church-style.hpp
    src/console/console.hpp
    src/console/widgets.cpp
    src/console/widgets.hpp
    src/dsp/device.hpp
    src/health.cpp
    src/health.hpp
    src/hub.cpp
    src/hub.hpp
    src/layout.cpp
    src/layout.hpp
    src/mixer-link.cpp
    src/mixer-link.hpp
    src/mixer-strips.cpp
    src/mixer-strips.hpp
    src/mixer-window.cpp
    src/mixer-window.hpp
    src/motion.cpp
    src/motion.hpp
    src/multiview.cpp
    src/multiview.hpp
    src/options.cpp
    src/options.hpp
    src/panel-docks.cpp
    src/panel-docks.hpp
    src/panel-group.cpp
    src/panel-group.hpp
    src/plugin-main.cpp
    src/protection.cpp
    src/protection.hpp
    src/scenes-dock.cpp
    src/scenes-dock.hpp
    src/screens.cpp
    src/screens.hpp
    src/source-look.cpp
    src/source-look.hpp
    src/sources-dock.cpp
    src/sources-dock.hpp
    src/switcher.cpp
    src/switcher.hpp
    src/thumbnails.cpp
    src/thumbnails.hpp
    src/titlebars.cpp
    src/titlebars.hpp
    src/topbar-dock.cpp
    src/topbar-dock.hpp
)

if(OS_WINDOWS)
  # Dark title bars (DwmSetWindowAttribute)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE dwmapi)
endif()

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})
