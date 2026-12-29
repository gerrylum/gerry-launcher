cmake_minimum_required(VERSION 3.16)
# Two numbers: version.txt is what people see. build.txt goes up by one with every release, and boards compare only that.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS version.txt build.txt)
file(STRINGS version.txt VERSION_NAME LIMIT_COUNT 1)
file(STRINGS build.txt BUILD_NUMBER LIMIT_COUNT 1)
set(PROJECT_VER "${BUILD_NUMBER} ${VERSION_NAME}")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(glass_os)
