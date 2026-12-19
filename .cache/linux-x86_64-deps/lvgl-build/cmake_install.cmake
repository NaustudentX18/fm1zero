# Install script for directory: /home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-src

# Set the install prefix
if(NOT DEFINED CMAKE_INSTALL_PREFIX)
  set(CMAKE_INSTALL_PREFIX "/home/forest/Work/projects/fm1zero/build/linux-x86-64/install")
endif()
string(REGEX REPLACE "/$" "" CMAKE_INSTALL_PREFIX "${CMAKE_INSTALL_PREFIX}")

# Set the install configuration name.
if(NOT DEFINED CMAKE_INSTALL_CONFIG_NAME)
  if(BUILD_TYPE)
    string(REGEX REPLACE "^[^A-Za-z0-9_]+" ""
           CMAKE_INSTALL_CONFIG_NAME "${BUILD_TYPE}")
  else()
    set(CMAKE_INSTALL_CONFIG_NAME "Release")
  endif()
  message(STATUS "Install configuration: \"${CMAKE_INSTALL_CONFIG_NAME}\"")
endif()

# Set the component getting installed.
if(NOT CMAKE_INSTALL_COMPONENT)
  if(COMPONENT)
    message(STATUS "Install component: \"${COMPONENT}\"")
    set(CMAKE_INSTALL_COMPONENT "${COMPONENT}")
  else()
    set(CMAKE_INSTALL_COMPONENT)
  endif()
endif()

# Install shared libraries without execute permission?
if(NOT DEFINED CMAKE_INSTALL_SO_NO_EXE)
  set(CMAKE_INSTALL_SO_NO_EXE "0")
endif()

# Is this installation the result of a crosscompile?
if(NOT DEFINED CMAKE_CROSSCOMPILING)
  set(CMAKE_CROSSCOMPILING "FALSE")
endif()

# Set path to fallback-tool for dependency-resolution.
if(NOT DEFINED CMAKE_OBJDUMP)
  set(CMAKE_OBJDUMP "/usr/bin/objdump")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/lvgl" TYPE DIRECTORY FILES "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-src/src" FILES_MATCHING REGEX "/[^/]*\\.h$" REGEX "/[^/]*\\_private\\.h$" EXCLUDE)
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/lvgl" TYPE FILE FILES
    "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-src/lv_version.h"
    "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-src/lvgl.h"
    "/home/forest/Work/projects/fm1zero/src/config/lv_conf.h"
    "/home/forest/Work/projects/fm1zero/src/config/lv_conf_cm0.h"
    "/home/forest/Work/projects/fm1zero/src/config/lv_conf_desktop.h"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  if(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Dd][Ee][Bb][Uu][Gg])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-build/lib/Debug/liblvgl.a")
  elseif(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Rr][Ee][Ll][Ee][Aa][Ss][Ee])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-build/lib/Release/liblvgl.a")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/lvgl" TYPE FILE FILES
    "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-src/lv_version.h"
    "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-src/lvgl.h"
    "/home/forest/Work/projects/fm1zero/src/config/lv_conf.h"
    "/home/forest/Work/projects/fm1zero/src/config/lv_conf_cm0.h"
    "/home/forest/Work/projects/fm1zero/src/config/lv_conf_desktop.h"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/share/pkgconfig" TYPE FILE FILES "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-build/lvgl.pc")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  if(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Dd][Ee][Bb][Uu][Gg])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-build/lib/Debug/liblvgl_thorvg.a")
  elseif(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Rr][Ee][Ll][Ee][Aa][Ss][Ee])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-build/lib/Release/liblvgl_thorvg.a")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/lvgl" TYPE FILE FILES
    "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-src/lv_version.h"
    "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-src/lvgl.h"
    "/home/forest/Work/projects/fm1zero/src/config/lv_conf.h"
    "/home/forest/Work/projects/fm1zero/src/config/lv_conf_cm0.h"
    "/home/forest/Work/projects/fm1zero/src/config/lv_conf_desktop.h"
    )
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/home/forest/Work/projects/fm1zero/.cache/linux-x86_64-deps/lvgl-build/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
