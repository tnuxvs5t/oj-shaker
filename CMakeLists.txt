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
    src/semantic_index.cpp
    src/slicer.cpp
)

target_include_directories(ojx_core PUBLIC include)

find_package(Threads REQUIRED)
target_link_libraries(ojx_core PUBLIC Threads::Threads)

option(OJX_ENABLE_LIBCLANG "Use libclang for precise declaration dependencies" ON)
set(OJX_HAVE_LIBCLANG FALSE)
if(OJX_ENABLE_LIBCLANG)
    file(GLOB OJX_LLVM_PREFIXES LIST_DIRECTORIES TRUE
        "/usr/lib/llvm-*"
        "/usr/local/opt/llvm*"
        "/opt/homebrew/opt/llvm*"
    )
    list(SORT OJX_LLVM_PREFIXES COMPARE NATURAL ORDER DESCENDING)
    if(DEFINED ENV{LLVM_ROOT})
        list(PREPEND OJX_LLVM_PREFIXES "$ENV{LLVM_ROOT}")
    endif()
    if(DEFINED ENV{CLANG_ROOT})
        list(PREPEND OJX_LLVM_PREFIXES "$ENV{CLANG_ROOT}")
    endif()
    set(OJX_LIBCLANG_INCLUDE_HINTS)
    set(OJX_LIBCLANG_LIBRARY_HINTS)
    foreach(OJX_LLVM_PREFIX IN LISTS OJX_LLVM_PREFIXES)
        list(APPEND OJX_LIBCLANG_INCLUDE_HINTS "${OJX_LLVM_PREFIX}/include")
        list(APPEND OJX_LIBCLANG_LIBRARY_HINTS "${OJX_LLVM_PREFIX}/lib")
    endforeach()
    find_path(OJX_LIBCLANG_INCLUDE_DIR clang-c/Index.h
        HINTS ${OJX_LIBCLANG_INCLUDE_HINTS}
    )
    find_library(OJX_LIBCLANG_LIBRARY
        NAMES clang
        HINTS ${OJX_LIBCLANG_LIBRARY_HINTS}
    )
    if(OJX_LIBCLANG_INCLUDE_DIR AND OJX_LIBCLANG_LIBRARY)
        set(OJX_HAVE_LIBCLANG TRUE)
        message(STATUS "oj-shaker-X semantic backend: ${OJX_LIBCLANG_LIBRARY}")
        target_include_directories(ojx_core PRIVATE "${OJX_LIBCLANG_INCLUDE_DIR}")
        target_link_libraries(ojx_core PUBLIC "${OJX_LIBCLANG_LIBRARY}")
        target_compile_definitions(ojx_core PRIVATE OJX_HAVE_LIBCLANG=1)
    else()
        message(WARNING
            "libclang development files not found; using token dependency graph")
    endif()
else()
    message(STATUS "oj-shaker-X semantic backend disabled; using token dependency graph")
endif()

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
