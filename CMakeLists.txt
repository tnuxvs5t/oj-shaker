cmake_minimum_required(VERSION 3.20)

project(oj_shaker_x VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(ojx_core STATIC
    src/bundler.cpp
    src/compile_database.cpp
    src/process.cpp
    src/slicer.cpp
)

target_include_directories(ojx_core PUBLIC include)

find_package(Threads REQUIRED)
target_link_libraries(ojx_core PUBLIC Threads::Threads)

add_executable(ojx src/main.cpp)
target_link_libraries(ojx PRIVATE ojx_core)

install(TARGETS ojx RUNTIME DESTINATION bin)

target_compile_options(ojx_core PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall;-Wextra;-Wpedantic;-Wconversion;-Wshadow>
)
target_compile_options(ojx PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall;-Wextra;-Wpedantic;-Wconversion;-Wshadow>
)

enable_testing()
add_subdirectory(tests)
