# ironboot core: portable boot logic + vendored Monocypher.
add_library(monocypher STATIC
    ${CMAKE_CURRENT_LIST_DIR}/../third_party/monocypher/monocypher.c
    ${CMAKE_CURRENT_LIST_DIR}/../third_party/monocypher/monocypher-ed25519.c)
target_include_directories(monocypher PUBLIC ${CMAKE_CURRENT_LIST_DIR}/../third_party/monocypher)

add_library(ib_core STATIC
    ${CMAKE_CURRENT_LIST_DIR}/src/image.c
    ${CMAKE_CURRENT_LIST_DIR}/src/journal.c
    ${CMAKE_CURRENT_LIST_DIR}/src/boot.c
    ${CMAKE_CURRENT_LIST_DIR}/src/keys_dev.c)
target_include_directories(ib_core PUBLIC ${CMAKE_CURRENT_LIST_DIR}/include)
target_link_libraries(ib_core PUBLIC monocypher)
option(IB_WERROR "Treat warnings as errors" ON)
target_compile_options(ib_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
if(IB_WERROR)
    target_compile_options(ib_core PRIVATE -Werror)
endif()
