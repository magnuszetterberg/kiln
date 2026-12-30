# Builds programs for Windows on Linux: cmake -DCMAKE_TOOLCHAIN_FILE=cmake/windows-mingw.cmake
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
# Debian names it after the C library, because it has another one for old versions of Windows.
find_program(KILN_MINGW NAMES x86_64-w64-mingw32ucrt-g++ x86_64-w64-mingw32-g++ REQUIRED
    DOC "MinGW-w64, from the g++-mingw-w64-ucrt64 package on Debian")
string(REGEX REPLACE "g\\+\\+$" "" KILN_MINGW_TOOLS "${KILN_MINGW}")
set(CMAKE_C_COMPILER ${KILN_MINGW_TOOLS}gcc)
set(CMAKE_CXX_COMPILER ${KILN_MINGW_TOOLS}g++)
set(CMAKE_RC_COMPILER ${KILN_MINGW_TOOLS}windres)
# Programs come from Linux, and everything else from Windows.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
get_filename_component(KILN_MINGW_NAME "${KILN_MINGW_TOOLS}" NAME)
string(REGEX REPLACE "-$" "" KILN_MINGW_NAME "${KILN_MINGW_NAME}")
set(CMAKE_FIND_ROOT_PATH /usr/${KILN_MINGW_NAME})
# ctest starts the programs with it.
find_program(KILN_WINE wine)
if(KILN_WINE)
    get_filename_component(CMAKE_CROSSCOMPILING_EMULATOR
        "${CMAKE_CURRENT_LIST_DIR}/../tools/ci/wine.sh" ABSOLUTE)
endif()
