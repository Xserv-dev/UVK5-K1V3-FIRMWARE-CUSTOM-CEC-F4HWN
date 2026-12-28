cmake_minimum_required(VERSION 3.22)

set(CMAKE_TOOLCHAIN_FILE
    "${CMAKE_CURRENT_LIST_DIR}/arm-none-eabi-toolchain.cmake"
    CACHE FILEPATH "ARM GNU toolchain" FORCE)

project(tk11_cechwn C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

file(GLOB_RECURSE TK11_C_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c")
file(GLOB_RECURSE TK11_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")

set(TK11_INCLUDE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/CMSIS/Include")
foreach(header IN LISTS TK11_HEADERS)
    get_filename_component(header_dir "${header}" DIRECTORY)
    list(APPEND TK11_INCLUDE_DIRS "${header_dir}")
endforeach()
list(REMOVE_DUPLICATES TK11_INCLUDE_DIRS)

add_executable(tk11-cechwn ${TK11_C_SOURCES} start.s)
target_include_directories(tk11-cechwn PRIVATE ${TK11_INCLUDE_DIRS})
target_compile_definitions(tk11-cechwn PRIVATE
    CECHWN_TK11_PORT=1
    PRINTF_DISABLE_SUPPORT_FLOAT
    PRINTF_DISABLE_SUPPORT_EXPONENTIAL
    PRINTF_DISABLE_SUPPORT_LONG_LONG
    PRINTF_DISABLE_SUPPORT_PTRDIFF_T)
target_compile_options(tk11-cechwn PRIVATE
    -mcpu=cortex-m3
    -mthumb
    -Os
    -flto
    -Wall
    -Wextra
    -Werror=redundant-decls
    -ffunction-sections
    -fdata-sections
    $<$<COMPILE_LANGUAGE:C>:-std=c11>)

target_link_options(tk11-cechwn PRIVATE
    -mcpu=cortex-m3
    -mthumb
    -flto
    -nostartfiles
    "-T${CMAKE_CURRENT_SOURCE_DIR}/linker.ld"
    "-L${CMAKE_CURRENT_SOURCE_DIR}"
    "-Wl,--gc-sections"
    "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/tk11-cechwn.map")
target_link_libraries(tk11-cechwn PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/external/driver.a"
    c
    gcc)

add_custom_command(TARGET tk11-cechwn POST_BUILD
    COMMAND "${CMAKE_OBJCOPY}" -O binary
            "$<TARGET_FILE:tk11-cechwn>"
            "${CMAKE_CURRENT_BINARY_DIR}/tk11-cechwn.bin"
    COMMAND "${CMAKE_SIZE}" "$<TARGET_FILE:tk11-cechwn>"
    COMMENT "Generating TK11 firmware image"
    VERBATIM)
