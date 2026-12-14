# esp32-pocket-dmx: firmware for the Ulrich Radig "ESP32 WLAN DMX Node"
cmake_minimum_required(VERSION 3.22)

# Version shown on the page: 0.1.0 plus the git state at configure time (the page also shows a
# build id that changes with every build, see app.c).
execute_process(COMMAND git describe --always --dirty --abbrev=7
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                OUTPUT_VARIABLE git_ver OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
# configure again after every commit or staging, so the version follows (editing alone does not)
foreach(f .git/HEAD .git/index .git/logs/HEAD)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${f})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${f})
    endif()
endforeach()
if(git_ver)
    set(PROJECT_VER "0.1.0-${git_ver}")
else()
    set(PROJECT_VER "0.1.0")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32-pocket-dmx)
