# Host build: unit tests, power-failure torture test.
#   cmake -S host -B build-host -DIB_SANITIZE=ON && cmake --build build-host
#   ctest --test-dir build-host --output-on-failure
cmake_minimum_required(VERSION 3.16)
project(ironboot_host C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
option(IB_SANITIZE "AddressSanitizer + UBSan" OFF)
option(IB_COVERAGE "gcov instrumentation" OFF)
if(IB_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
endif()
if(IB_COVERAGE)
    add_compile_options(--coverage -O0)
    add_link_options(--coverage)
endif()

include(../core/CMakeLists.txt)

add_library(ib_sim STATIC sim/flash_sim.c sim/image_builder.c)
target_include_directories(ib_sim PUBLIC sim)
target_link_libraries(ib_sim PUBLIC ib_core)

enable_testing()
foreach(t image journal boot power_fail)
    add_executable(test_${t} tests/test_${t}.c)
    target_include_directories(test_${t} PRIVATE tests)
    target_link_libraries(test_${t} PRIVATE ib_sim)
    add_test(NAME ${t} COMMAND test_${t})
endforeach()
set_tests_properties(power_fail PROPERTIES TIMEOUT 600)
