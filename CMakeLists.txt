# SPDX-License-Identifier: Apache-2.0
# NexoPass. The window is made with NovaToolkit (NTK).
cmake_minimum_required(VERSION 3.20)
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/resources/nexopass-version.txt NEXOPASS_VERSION LIMIT_COUNT 1)
project(NexoPass VERSION ${NEXOPASS_VERSION} LANGUAGES CXX)
if(WIN32)
  enable_language(RC)
endif()

option(NEXOPASS_GUI "Build the window (needs NTK)" ON)
option(NEXOPASS_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/resources)
set(NEXOPASS_TEST_RESOURCES ${RESOURCES} CACHE STRING "Where the tests look for the word list: tests for another computer run there")

if(MSVC)
  add_compile_options(/W4 /WX /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wformat=2 -Werror)
  if(CMAKE_CXX_COMPILER_ID STREQUAL GNU AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 13)
    add_compile_options(-Wno-restrict)  # wrong about "text" + std::string (GCC bug 105651)
  endif()
endif()
if(NEXOPASS_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all)
  add_link_options(-fsanitize=address,undefined)
endif()

find_package(Threads REQUIRED)
if(WIN32)
  set(ZLIB_USE_STATIC_LIBS ON)  # one .exe without DLLs
endif()
if(ANDROID)  # part of the NDK
  add_library(ZLIB::ZLIB INTERFACE IMPORTED)
  set_target_properties(ZLIB::ZLIB PROPERTIES INTERFACE_LINK_LIBRARIES z)
else()
  find_package(ZLIB REQUIRED)
endif()
find_package(Botan 3 REQUIRED CONFIG)

add_library(nexopass-core STATIC
  src/core/breaches.cc src/core/crypto.cc src/core/files.cc src/core/keyring.cc src/core/lowercase.cc
  src/core/openpgp.cc src/core/passwords.cc src/core/settings.cc src/core/vault.cc src/app/state.cc)
target_include_directories(nexopass-core PUBLIC src)
target_include_directories(nexopass-core SYSTEM PRIVATE third_party)
target_link_libraries(nexopass-core PUBLIC Botan::Botan-static PRIVATE ZLIB::ZLIB Threads::Threads)
if(NOT ANDROID)
  target_sources(nexopass-core PRIVATE src/platform/tpm.cc)
endif()
if(WIN32)
  target_compile_definitions(nexopass-core PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    _WIN32_WINNT=0x0A00)  # Windows 10: TBS knows TPM 2.0
  target_sources(nexopass-core PRIVATE src/platform/http_windows.cc)
  target_link_libraries(nexopass-core PRIVATE tbs winhttp)
elseif(NOT ANDROID)
  find_package(CURL REQUIRED)
  target_sources(nexopass-core PRIVATE src/platform/http_curl.cc)
  target_link_libraries(nexopass-core PRIVATE CURL::libcurl)
endif()

if(NOT ANDROID)
enable_testing()
add_executable(nexopass-tests tests/main.cc tests/test_core.cc tests/test_keyring.cc tests/test_state.cc)
target_link_libraries(nexopass-tests PRIVATE nexopass-core)
file(STRINGS tests/java-lowercase.sha256 JAVA_LOWERCASE LIMIT_COUNT 1)
target_compile_definitions(nexopass-tests PRIVATE NEXOPASS_RESOURCES="${NEXOPASS_TEST_RESOURCES}" JAVA_LOWERCASE_SHA256="${JAVA_LOWERCASE}")
# In groups, so that ctest -j runs the slow Argon2 tests side by side.
set(TEST_GROUPS passwords_ modes site_ lowercase_ master_ openpgp_ vault_two_ vault_damage files_ directories_ merge_ options breaches breach_answers_
    keyring_password keyring_two_ keyring_is_ keyring_moves_ old_pin old_phone touch_opens_ touch_is_ keyring_damage_
    state_first_ state_recovers_ state_old_ state_names_ state_single_ idle_)
add_test(NAME every_test_has_a_group COMMAND nexopass-tests --groups ${TEST_GROUPS} tpm_)
foreach(group ${TEST_GROUPS})
  add_test(NAME ${group} COMMAND nexopass-tests ${group})
endforeach()
find_program(SWTPM swtpm)
if(SWTPM)
  add_test(NAME tpm COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/tpm.sh $<TARGET_FILE:nexopass-tests> tpm_)
  set_tests_properties(tpm PROPERTIES ENVIRONMENT "SWTPM=${SWTPM}")
else()
  message(WARNING "swtpm not found: the TPM is not tested")
endif()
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
  set(WINDOW src/app/main.cc src/app/window.cc src/app/layout.cc src/app/clipboard.cc ${GENERATED}/resources.cc)
  if(ANDROID)  # Java loads it; packaging/android/apk.sh makes the app
    add_library(nexopass-gui SHARED ${WINDOW} src/platform/android.cc)
    set_target_properties(nexopass-gui PROPERTIES OUTPUT_NAME nexopass)
  else()
    add_executable(nexopass-gui WIN32 ${WINDOW})
  endif()
  if(WIN32)
    # 26.12.02 becomes 26,12,2,0: a number with a leading 0 would be octal.
    string(REPLACE "." ";" numbers ${NEXOPASS_VERSION}.0)
    list(SUBLIST numbers 0 4 numbers)
    list(TRANSFORM numbers REPLACE "^0+([0-9])" "\\1")
    list(JOIN numbers "," numbers)
    configure_file(packaging/windows/nexopass.rc.in ${GENERATED}/nexopass.rc @ONLY)
    target_sources(nexopass-gui PRIVATE ${GENERATED}/nexopass.rc)
    set_target_properties(nexopass-gui PROPERTIES OUTPUT_NAME NexoPass)
  endif()
  target_include_directories(nexopass-gui PRIVATE ${GENERATED})
  target_compile_definitions(nexopass-gui PRIVATE NEXOPASS_VERSION="${NEXOPASS_VERSION}")
  target_link_libraries(nexopass-gui PRIVATE nexopass-core ntk::ntk)

  if(ANDROID)
    return()
  endif()
  include(GNUInstallDirs)
  install(TARGETS nexopass-gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  if(UNIX)
    install(FILES packaging/linux/nexopass-gui.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/icons/nexopass.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps RENAME nexopass-gui.png)
    install(FILES packaging/icons/nexopass.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps RENAME nexopass-gui.svg)
    install(FILES LICENSE NOTICE DESTINATION ${CMAKE_INSTALL_DOCDIR})
  endif()

  # cpack -G DEB, RPM or TGZ
  set(CPACK_PACKAGE_NAME nexopass-gui)
  set(CPACK_PACKAGE_VENDOR Nexoniarz)
  set(CPACK_PACKAGE_CONTACT "Nexoniarz <nexoniarz@users.noreply.github.com>")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Passwords made from a master, nothing stored in plain text")
  set(CPACK_PACKAGE_HOMEPAGE_URL https://github.com/Nexoniarz/NexoPass)
  set(CPACK_PACKAGE_VERSION ${NEXOPASS_VERSION})
  set(CPACK_STRIP_FILES ON)
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  set(CPACK_DEBIAN_PACKAGE_SECTION utils)
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
  set(CPACK_RPM_PACKAGE_LICENSE Apache-2.0)
  set(CPACK_RPM_PACKAGE_GROUP Applications/System)
  include(CPack)
endif()
