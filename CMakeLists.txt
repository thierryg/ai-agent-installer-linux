# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.22)
file(STRINGS VERSION AAM_VERSION LIMIT_COUNT 1)
project(AiAgentManager VERSION ${AAM_VERSION}
        DESCRIPTION "System tray manager for AI agents on Linux"
        HOMEPAGE_URL "https://github.com/thierryg/ai-agent-installer-linux"
        LANGUAGES CXX)

option(AAM_BUILD_TESTS "Build the unit tests" ON)
option(AAM_COVERAGE "Instrument the code for coverage" OFF)
option(AAM_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(AAM_WERROR "Treat warnings as errors" OFF)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(CheckCXXSourceCompiles)
set(CMAKE_REQUIRED_FLAGS "-std=c++23")
check_cxx_source_compiles("#include <expected>
int main() { std::expected<int, int> e = 1; return e.value() - 1; }" AAM_HAS_EXPECTED)
unset(CMAKE_REQUIRED_FLAGS)
if(NOT AAM_HAS_EXPECTED)
    message(FATAL_ERROR "std::expected is missing: use GCC 12 or later (e.g. CXX=g++-12), or run 'make deps'.")
endif()

include(GNUInstallDirs)
find_package(Qt6 6.2 REQUIRED COMPONENTS Core Gui Widgets Network Svg)
find_package(SQLite3 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)
pkg_check_modules(LIBARCHIVE REQUIRED IMPORTED_TARGET libarchive)

add_library(aam_options INTERFACE)
target_compile_options(aam_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wno-missing-field-initializers
                       $<$<BOOL:${AAM_WERROR}>:-Werror>)
target_include_directories(aam_options INTERFACE src)
target_compile_definitions(aam_options INTERFACE
    AAM_VERSION="${PROJECT_VERSION}"
    AAM_INSTALL_DATADIR="${CMAKE_INSTALL_FULL_DATADIR}/ai-agent-manager"
    AAM_INSTALL_LIBEXECDIR="${CMAKE_INSTALL_FULL_LIBEXECDIR}/ai-agent-manager"
    AAM_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
if(AAM_COVERAGE)
    target_compile_options(aam_options INTERFACE --coverage -O0 -g)
    target_link_options(aam_options INTERFACE --coverage)
endif()
if(AAM_SANITIZE)
    target_compile_options(aam_options INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
    target_link_options(aam_options INTERFACE -fsanitize=address,undefined)
endif()

file(GLOB CORE_SOURCES CONFIGURE_DEPENDS
     src/core/*.cpp src/platform/*.cpp src/catalog/*.cpp src/agents/*.cpp src/auth/*.cpp
     src/updates/*.cpp src/editor/*.cpp src/repo/*.cpp src/sessions/*.cpp src/backup/*.cpp
     src/enterprise/*.cpp src/ide/*.cpp src/discovery/*.cpp src/announce/*.cpp src/models/*.cpp src/app/*.cpp)
add_library(aamcore STATIC ${CORE_SOURCES})
target_link_libraries(aamcore PUBLIC aam_options Qt6::Core Qt6::Network SQLite::SQLite3
                      PkgConfig::LIBSECRET PkgConfig::LIBARCHIVE)

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/cli/main.cpp)
    add_executable(aamctl src/cli/main.cpp)
    target_link_libraries(aamctl PRIVATE aamcore)
    add_executable(aam-helper src/helper/main.cpp)
    target_link_libraries(aam-helper PRIVATE aamcore)
    file(GLOB UI_SOURCES CONFIGURE_DEPENDS src/ui/*.cpp src/ui/*.h)
    list(FILTER UI_SOURCES EXCLUDE REGEX "/main\\.cpp$")
    add_library(aamui STATIC ${UI_SOURCES})
    target_link_libraries(aamui PUBLIC aamcore Qt6::Gui Qt6::Widgets Qt6::Svg)
    add_executable(aam src/ui/main.cpp)
    target_link_libraries(aam PRIVATE aamui)

    install(TARGETS aam aamctl RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(TARGETS aam-helper RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/ai-agent-manager)
    install(DIRECTORY catalog assets translations help
            DESTINATION ${CMAKE_INSTALL_DATADIR}/ai-agent-manager)
    install(FILES LICENSE NOTICE CHANGELOG.md DESTINATION ${CMAKE_INSTALL_DATADIR}/ai-agent-manager)
    install(FILES assets/icons/aam.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
            RENAME ai-agent-manager.svg)
    install(FILES packaging/ai-agent-manager.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/aam.1 packaging/aamctl.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
    configure_file(packaging/policy.xml.in io.github.thierryg.aiagentmanager.policy @ONLY)
    if(NOT CMAKE_INSTALL_PREFIX MATCHES "^/home/")
        install(FILES ${CMAKE_CURRENT_BINARY_DIR}/io.github.thierryg.aiagentmanager.policy
                DESTINATION /usr/share/polkit-1/actions COMPONENT polkit EXCLUDE_FROM_ALL)
    endif()
endif()

if(AAM_BUILD_TESTS)
    enable_testing()
    find_package(GTest REQUIRED)
    add_subdirectory(tests)
endif()
