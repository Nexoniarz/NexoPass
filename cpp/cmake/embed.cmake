# SPDX-License-Identifier: Apache-2.0
# Turns files into C++ arrays, so the program is one file:
#   cmake -DOUT=dir "-DFILES=kName=path;..." -P embed.cmake
set(header "#pragma once\n#include <string_view>\nnamespace nexopass {\n")
set(source "#include \"resources.h\"\nnamespace nexopass {\n")
foreach(item ${FILES})
  string(REGEX MATCH "^([^=]+)=(.*)$" _ "${item}")
  set(name ${CMAKE_MATCH_1})
  file(READ "${CMAKE_MATCH_2}" bytes HEX)
  string(LENGTH "${bytes}" size)
  math(EXPR size "${size} / 2")
  string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
  string(APPEND header "extern const std::string_view ${name};\n")
  # Unsigned, since bytes above 127 don't fit a char everywhere.
  string(APPEND source "static constexpr unsigned char ${name}Bytes[] = {${bytes}0};\n"
    "const std::string_view ${name}(reinterpret_cast<const char *>(${name}Bytes), ${size});\n")
endforeach()
file(WRITE ${OUT}/resources.h "${header}}\n")
file(WRITE ${OUT}/resources.cc "${source}}\n")
