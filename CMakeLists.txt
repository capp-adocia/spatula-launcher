# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.16)
project(spatula_launcher VERSION 0.2.0 LANGUAGES C CXX)

find_package(OpenGL REQUIRED)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(LibArchive REQUIRED)
find_package(ZLIB REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl>=7.81)
find_package(Threads REQUIRED)
include(ExternalProject)
add_subdirectory(third_party)

set(ARIA2_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/aria2")
set(ARIA2_BUILD_SOURCE_DIR "${CMAKE_BINARY_DIR}/aria2-source")
set(ARIA2_BUILD_DIR "${CMAKE_BINARY_DIR}/aria2-build")
set(ARIA2_INSTALL_DIR "${CMAKE_BINARY_DIR}/aria2-install")
set(ARIA2_EXECUTABLE "${ARIA2_INSTALL_DIR}/bin/aria2c")

ExternalProject_Add(aria2-build
    PREFIX "${CMAKE_BINARY_DIR}/aria2-external"
    SOURCE_DIR "${ARIA2_BUILD_SOURCE_DIR}"
    BINARY_DIR "${ARIA2_BUILD_DIR}"
    DOWNLOAD_COMMAND ${CMAKE_COMMAND} -E copy_directory "${ARIA2_SOURCE_DIR}" "${ARIA2_BUILD_SOURCE_DIR}"
    CONFIGURE_COMMAND /bin/sh -c
        "cd '${ARIA2_BUILD_SOURCE_DIR}' && autoreconf -fi -I m4 && cd '${ARIA2_BUILD_DIR}' && CFLAGS='-O2 -DNDEBUG' CXXFLAGS='-O2 -DNDEBUG' '${ARIA2_BUILD_SOURCE_DIR}/configure' --prefix='${ARIA2_INSTALL_DIR}' --disable-shared --enable-static --disable-bittorrent --disable-metalink --disable-websocket --without-libxml2 --without-libexpat --without-libgcrypt --without-libcares --without-libssh2 --without-libuv --without-sqlite3 --with-openssl"
    BUILD_COMMAND ${CMAKE_MAKE_PROGRAM} -j2
    INSTALL_COMMAND ${CMAKE_MAKE_PROGRAM} install
    BUILD_BYPRODUCTS "${ARIA2_EXECUTABLE}"
)

add_executable(spatula-launcher
    main.cpp
    src/core/localization.cpp
    src/app/application.cpp
    src/app/sdl_process.cpp
    src/app/window.cpp
    src/launcher/launcher.cpp
    src/launcher/runtime_setup.cpp
    src/launcher/update_check.cpp
    src/ui/launcher_view.cpp
)
target_compile_features(spatula-launcher PRIVATE cxx_std_20)
target_compile_definitions(spatula-launcher PRIVATE SPATULA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(spatula-launcher PRIVATE SPATULA_ARIA2_PATH="${ARIA2_EXECUTABLE}")
target_include_directories(spatula-launcher PRIVATE src third_party/SDL3/src/video/khronos)
target_link_libraries(spatula-launcher PRIVATE spatula_imgui OpenGL::GL PkgConfig::CURL OpenSSL::Crypto Threads::Threads LibArchive::LibArchive ZLIB::ZLIB)
add_dependencies(spatula-launcher aria2-build)

install(TARGETS spatula-launcher RUNTIME DESTINATION bin)
install(PROGRAMS "${ARIA2_EXECUTABLE}" DESTINATION lib/spatula-launcher)
install(DIRECTORY third_party/aria2/ DESTINATION share/doc/spatula-launcher/aria2-source
    PATTERN "VERSION.lock" EXCLUDE)
install(FILES third_party/aria2/VERSION.lock DESTINATION share/doc/spatula-launcher)
install(FILES third_party/aria2/COPYING third_party/aria2/LICENSE.OpenSSL
    DESTINATION share/doc/spatula-launcher/aria2)
install(FILES LICENSE DESTINATION share/doc/spatula-launcher)
install(PROGRAMS tools/umu/umu-run DESTINATION lib/spatula-launcher/umu)
install(FILES tools/umu/LICENSE DESTINATION share/doc/spatula-launcher RENAME umu-LICENSE)
install(DIRECTORY locales/ DESTINATION share/spatula-launcher/locales)
install(FILES packaging/spatula-launcher.desktop DESTINATION share/applications)
install(FILES third_party/SDL3/LICENSE.txt DESTINATION share/doc/spatula-launcher RENAME SDL3-LICENSE)
install(FILES third_party/imgui/LICENSE.txt DESTINATION share/doc/spatula-launcher RENAME ImGui-LICENSE)

set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGE_NAME spatula-launcher)
set(CPACK_PACKAGE_CONTACT "Spatula Launcher")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_CONFLICTS "jkchess-launcher")
set(CPACK_DEBIAN_PACKAGE_REPLACES "jkchess-launcher")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "ca-certificates, fonts-noto-cjk, python3, tar, xz-utils")
include(CPack)
