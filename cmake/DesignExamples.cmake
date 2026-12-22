# 093D: the finished design examples agents can read are part of the binary, so
# an installed ARK needs no example folder. Each file is one JSON recipe.
file(GLOB ark_design_examples CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/examples/design/*.json")
list(SORT ark_design_examples)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ark_design_examples})
set(ark_design_examples_source "// Generated from examples/design by cmake/DesignExamples.cmake.\n")
foreach(path IN LISTS ark_design_examples)
  file(READ "${path}" text)
  string(LENGTH "${text}" length)
  # MSVC limits one string literal to about 16 KB; recipes stay well below it.
  if(length GREATER 15000)
    message(FATAL_ERROR "Design example is larger than 15000 characters: ${path}")
  endif()
  string(APPEND ark_design_examples_source "R\"ARKEXAMPLE(${text})ARKEXAMPLE\",\n")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/ark/design_examples_data.inl" CONTENT "@ark_design_examples_source@" @ONLY NEWLINE_STYLE LF)
