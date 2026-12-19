# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.16)
project(spatula_launcher VERSION 0.1.0 LANGUAGES C CXX)

find_package(OpenGL REQUIRED)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(LibArchive REQUIRED)
find_package(ZLIB REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl>=7.81)
find_package(Threads REQUIRED)
add_subdirectory(third_party)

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
target_include_directories(spatula-launcher PRIVATE src third_party/SDL3/src/video/khronos)
target_link_libraries(spatula-launcher PRIVATE spatula_imgui OpenGL::GL PkgConfig::CURL OpenSSL::Crypto Threads::Threads LibArchive::LibArchive ZLIB::ZLIB)

install(TARGETS spatula-launcher RUNTIME DESTINATION bin)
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
