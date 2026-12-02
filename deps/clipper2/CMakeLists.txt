# The Clipper2 sources copied from OrcaSlicer's deps_src/clipper2/Clipper2Lib.
#
# Only the two translation units the tool needs are built (the boolean engine and the offsetter).
# The allocator in clipper.engine.cpp uses tbbmalloc when the oneapi/tbb headers are available and
# plain malloc otherwise, so this folder builds both inside the OrcaSlicer tree and standalone.
add_library(Clipper2 STATIC
    src/clipper.engine.cpp
    src/clipper.offset.cpp
)

target_include_directories(Clipper2 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(Clipper2 PUBLIC cxx_std_17)

if (MSVC)
    target_compile_options(Clipper2 PRIVATE /W3)
else()
    target_compile_options(Clipper2 PRIVATE -O2)
endif()

set_target_properties(Clipper2 PROPERTIES FOLDER deps)
