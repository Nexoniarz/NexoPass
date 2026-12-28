# SPDX-License-Identifier: Apache-2.0
# NexoPass for the PC. The window is made with NovaToolkit (NTK).
cmake_minimum_required(VERSION 3.20)
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/shared/resources/nexopass-version.txt NEXOPASS_VERSION LIMIT_COUNT 1)
project(NexoPass VERSION ${NEXOPASS_VERSION} LANGUAGES CXX)

option(NEXOPASS_GUI "Build the window (needs NTK)" ON)
option(NEXOPASS_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/shared/resources)

if(MSVC)
  add_compile_options(/W4 /WX /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wformat=2 -Werror)
endif()
if(NEXOPASS_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all)
  add_link_options(-fsanitize=address,undefined)
endif()

find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Botan 3 REQUIRED CONFIG)

add_library(nexopass-core STATIC
  src/core/breaches.cc src/core/crypto.cc src/core/files.cc src/core/keyring.cc src/core/lowercase.cc
  src/core/openpgp.cc src/core/passwords.cc src/core/settings.cc src/core/vault.cc src/platform/tpm.cc src/app/state.cc)
target_include_directories(nexopass-core PUBLIC src)
target_include_directories(nexopass-core SYSTEM PRIVATE third_party)
target_link_libraries(nexopass-core PUBLIC Botan::Botan-static PRIVATE ZLIB::ZLIB Threads::Threads)
if(WIN32)
  target_compile_definitions(nexopass-core PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_sources(nexopass-core PRIVATE src/platform/http_windows.cc)
  target_link_libraries(nexopass-core PRIVATE tbs winhttp)
else()
  find_package(CURL REQUIRED)
  target_sources(nexopass-core PRIVATE src/platform/http_curl.cc)
  target_link_libraries(nexopass-core PRIVATE CURL::libcurl)
endif()

enable_testing()
add_executable(nexopass-tests tests/main.cc tests/test_core.cc tests/test_keyring.cc tests/test_state.cc)
target_link_libraries(nexopass-tests PRIVATE nexopass-core)
file(STRINGS tests/java-lowercase.sha256 JAVA_LOWERCASE LIMIT_COUNT 1)
target_compile_definitions(nexopass-tests PRIVATE NEXOPASS_RESOURCES="${RESOURCES}" JAVA_LOWERCASE_SHA256="${JAVA_LOWERCASE}")
# In groups, so that ctest -j runs the slow Argon2 tests side by side.
foreach(group passwords_ modes site_ lowercase_ master_ openpgp_ vault_two_ vault_damage merge_ options breaches breach_answers_ keyring_password keyring_two_ keyring_is_ keyring_moves_ old_ keyring_damage_ state_first_ state_recovers_ state_old_ state_names_)
  add_test(NAME ${group} COMMAND nexopass-tests ${group})
endforeach()
find_program(SWTPM swtpm)
if(SWTPM)
  add_test(NAME tpm COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/tpm.sh $<TARGET_FILE:nexopass-tests> tpm_)
  set_tests_properties(tpm PROPERTIES ENVIRONMENT "SWTPM=${SWTPM}")
else()
  message(WARNING "swtpm not found: the TPM is not tested")
endif()

if(NEXOPASS_GUI)
  find_package(NTK REQUIRED CONFIG)
  find_package(Gettext REQUIRED)
  set(GENERATED ${CMAKE_CURRENT_BINARY_DIR}/generated)
  file(MAKE_DIRECTORY ${GENERATED})
  add_custom_command(OUTPUT ${GENERATED}/pl.mo
    COMMAND ${GETTEXT_MSGFMT_EXECUTABLE} --check -o ${GENERATED}/pl.mo ${CMAKE_CURRENT_SOURCE_DIR}/po/pl.po
    DEPENDS po/pl.po VERBATIM)
  add_custom_command(OUTPUT ${GENERATED}/resources.cc ${GENERATED}/resources.h
    COMMAND ${CMAKE_COMMAND} -DOUT=${GENERATED}
      "-DFILES=kWords=${RESOURCES}/eff_large_wordlist.txt;kBreaches=${RESOURCES}/breaches.tsv;kPolish=${GENERATED}/pl.mo"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS cmake/embed.cmake ${RESOURCES}/eff_large_wordlist.txt ${RESOURCES}/breaches.tsv ${GENERATED}/pl.mo VERBATIM)
  add_executable(nexopass-gui WIN32 src/app/main.cc src/app/window.cc src/app/layout.cc src/app/clipboard.cc
    ${GENERATED}/resources.cc)
  target_include_directories(nexopass-gui PRIVATE ${GENERATED})
  target_compile_definitions(nexopass-gui PRIVATE NEXOPASS_VERSION="${NEXOPASS_VERSION}")
  target_link_libraries(nexopass-gui PRIVATE nexopass-core ntk::ntk)
endif()
