# The chart generator backends this build compiles in.
#
# Each backend is one source file in src/generator/backends/ plus one branch
# here. A branch finds what the backend needs, adds its source to `target`,
# defines HARKER_GENERATOR_<NAME> so that generator_backends.hpp declares its
# factory, and links the backend's own libraries. Nothing else in the tree
# changes: the registry in generator.cpp picks the backend up by name.
#
# The backends are optional. With HARKER_ENABLE_AI=OFF this file is not even
# included, the generator target holds the interface, the registry and the
# reference backend, and no new dependency is linked.
include_guard(GLOBAL)

function(harker_add_generator_backends target)
  # No backend is registered yet. The first one goes here, for example:
  #
  #   find_package(Ncnn REQUIRED)
  #   target_sources(${target} PRIVATE
  #     "${CMAKE_CURRENT_SOURCE_DIR}/src/generator/backends/ncnn.cpp")
  #   target_compile_definitions(${target} PRIVATE HARKER_GENERATOR_NCNN)
  #   target_link_libraries(${target} PRIVATE ncnn::ncnn)

  message(FATAL_ERROR
    "HARKER_ENABLE_AI is ON, but no chart generator backend is registered in "
    "cmake/GeneratorBackends.cmake. Turn the option off, or add a backend.")
endfunction()
