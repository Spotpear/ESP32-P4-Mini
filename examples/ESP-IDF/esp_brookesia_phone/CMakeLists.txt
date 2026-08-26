# For more information about build system see
# https://docs.espressif.com/projects/esp-idf/en/latest/api-guides/build-system.html
# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.5)

# Windows has a ~32 KB command-line length limit. With the camera/WiFi stack the
# `main` component (which implicitly depends on every component) accumulates so many
# `-I` include flags that the compile command overflows, causing:
#   "CreateProcess: The parameter is incorrect. (is the command line too long?)"
# Force CMake/Ninja to write the include flags into a response file (@file) instead.
set(CMAKE_C_USE_RESPONSE_FILE_FOR_INCLUDES 1)
set(CMAKE_CXX_USE_RESPONSE_FILE_FOR_INCLUDES 1)
set(CMAKE_C_USE_RESPONSE_FILE_FOR_OBJECTS 1)
set(CMAKE_CXX_USE_RESPONSE_FILE_FOR_OBJECTS 1)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(phone_p4_function_ev_board)
