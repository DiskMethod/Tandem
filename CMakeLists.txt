cmake_minimum_required(VERSION 3.22)
project(Tandem VERSION 0.30.3 LANGUAGES C)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_CURRENT_BINARY_DIR)
    message(FATAL_ERROR "Use an out-of-tree build: cmake --preset dev")
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# The module shares C sources with the tests, but not their platform
# substitutes or the standalone storage library.
add_library(tandem_headers INTERFACE)
target_include_directories(tandem_headers INTERFACE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(tandem_headers INTERFACE -Wall -Wextra -Werror)

if(WIN32)
    include(cmake/Module.cmake)
else()
    option(TANDEM_SANITIZE "Check memory safety and undefined behavior" OFF)
    if(TANDEM_SANITIZE)
        target_compile_options(tandem_headers INTERFACE
            -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(tandem_headers INTERFACE -fsanitize=address,undefined)
    endif()

    # Standalone component. Not yet the live campaign worker.
    find_package(SQLite3 REQUIRED)
    if(NOT TARGET SQLite3::SQLite3)
        add_library(SQLite3::SQLite3 ALIAS SQLite::SQLite3)
    endif()
    add_library(tandem_storage STATIC
        src/library/storage/shelf.c
        src/library/storage/prior.c
        src/library/storage/receipts.c
        src/library/storage/return.c
        src/library/storage/cold.c
        src/library/storage/images.c
        src/library/storage/pump.c)
    target_link_libraries(tandem_storage PUBLIC tandem_headers SQLite3::SQLite3)

    # Read-only source navigation against the same definitions as the game module.
    add_executable(tandem-mission tools/mission.c)
    target_link_libraries(tandem-mission PRIVATE tandem_headers)

    include(CTest)
    if(BUILD_TESTING)
        add_subdirectory(tests)
    endif()
endif()
