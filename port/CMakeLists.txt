# Target build: bootloader + demo application for STM32F4.
#   cmake -S port -B build-arm -DCMAKE_TOOLCHAIN_FILE=$PWD/port/arm-none-eabi.cmake [-DIB_CONSOLE=semihost]
#   cmake --build build-arm
cmake_minimum_required(VERSION 3.16)
project(ironboot_stm32f4 C)
set(CMAKE_C_STANDARD 11)
set(IB_CONSOLE "usart2" CACHE STRING "Console backend: usart2 or semihost")

include(../core/CMakeLists.txt)

set(PORT ${CMAKE_CURRENT_LIST_DIR}/stm32f4)
add_library(ib_port STATIC ${PORT}/startup.c ${PORT}/console.c ${PORT}/flash_stm32f4.c)
target_include_directories(ib_port PUBLIC ${PORT})
target_link_libraries(ib_port PUBLIC ib_core)
target_compile_options(ib_port PRIVATE -Wall -Wextra -Werror)
if(IB_CONSOLE STREQUAL "semihost")
    target_compile_definitions(ib_port PRIVATE IB_CONSOLE_SEMIHOST)
endif()

function(ib_firmware name src ld)
    add_executable(${name}.elf ${src})
    target_link_libraries(${name}.elf PRIVATE ib_port)
    target_compile_options(${name}.elf PRIVATE -Wall -Wextra -Werror)
    target_link_options(${name}.elf PRIVATE -T${ld} -L${PORT} -Wl,-Map=${name}.map -Wl,--print-memory-usage)
    add_custom_command(TARGET ${name}.elf POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary ${name}.elf ${name}.bin
        COMMENT "objcopy ${name}.bin")
endfunction()

ib_firmware(ironboot ${PORT}/boot_main.c ${PORT}/bootloader.ld)
ib_firmware(demo_app ${CMAKE_CURRENT_LIST_DIR}/../app/app_main.c ${PORT}/app.ld)
