cmake_minimum_required(VERSION 3.16)
project(clipper_diff LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Clipper2 lives in deps/, as a static library, the way the slicer consumes its own dependencies.
add_subdirectory(deps/clipper2)

add_executable(clipper_diff
    main.cpp
    src/diff_clipped.cpp
)

target_include_directories(clipper_diff PRIVATE . src)
target_link_libraries(clipper_diff PRIVATE Clipper2)

if (MSVC)
    target_compile_options(clipper_diff PRIVATE /W3 /utf-8)
else()
    target_compile_options(clipper_diff PRIVATE -O2 -Wall -Wextra)
endif()
