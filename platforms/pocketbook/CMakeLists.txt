# Kobalt for PocketBook: Kobalt's shared modules (src/, as cmake/dependencies.cmake builds them
# for every product), the shared ReaderLifecycleController, the pbink inkview platform
# plugin (pbink/) and a small host (host/), linked into one static-Qt executable.
# Third-party libraries come from the shared dependency cache (Kobalt's own dependencies/
# recipes, built by tools/rebuild-deps.sh with the same toolchain) and are linked through the
# copy in KOBALT_DEPS, the paths the static Qt was built against. The reader engine
# (src/engine/blaze/) is built here from this repository, as on Kobo. See doc/building.md.
# The official PocketBook target (cmake/targets/pocketbook.cmake, src/hosts/pocketbook) is a
# separate port and is not used here.
cmake_minimum_required(VERSION 3.22)
project(KobaltPocketBook LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(KOBALT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "Kobalt source tree (this repository)")
# Normalised: the same file under two spellings is "multiple rules" to ninja.
get_filename_component(KOBALT_ROOT "${KOBALT_ROOT}" ABSOLUTE)
set(KOBALT_DEPS "/work/kobalt-deps" CACHE PATH "Prebuilt Kobalt dependencies: install/")
set(PB_SYSROOT "/work/sdk/SDK-B288/usr/arm-obreey-linux-gnueabi/sysroot" CACHE PATH "PocketBook SDK sysroot (inkview)")
set(PB_CACERT "/work/cacert.pem" CACHE FILEPATH "Mozilla CA bundle packaged for TLS (the firmware has no root store Qt finds)")
set(KOBALT_QT_MAJOR 5)
# The dependency set with libpng in it, as the static Qt links it (dependencies/cache.cmake).
set(KOBALT_POCKETBOOK_PORT ON)
# The standalone device hosts share one choice of platform implementations (src/platform).
set(KOBALT_TARGET pocketbook)

find_package(Qt5 REQUIRED COMPONENTS Core Gui Widgets Network Sql Sensors
    FbSupport EventDispatcherSupport ServiceSupport FontDatabaseSupport)

# The published dependency set and the repository's engine: prefix, CRENGINE_SOURCE and
# CRENGINE_BUILD, kobalt_engine_archives and the module functions.
set(KOBALT_DEPENDENCY_CACHE "/work/dependency-cache" CACHE PATH "Shared dependency cache (downloads/ holds the pinned source archives)")
include("${KOBALT_ROOT}/cmake/dependencies.cmake")
# One path for the libraries that Qt and Kobalt both link: the copy tools/rebuild-deps.sh keeps.
foreach(archive lib/libfreetype.a lib/libharfbuzz.a lib/libpng16.a lib/liblua.a)
    if(NOT EXISTS "${KOBALT_DEPS}/install/${archive}")
        message(FATAL_ERROR "${KOBALT_DEPS}/install has no ${archive}: run tools/rebuild-deps.sh for this tree first")
    endif()
    file(SHA256 "${prefix}/${archive}" published)
    file(SHA256 "${KOBALT_DEPS}/install/${archive}" linked)
    if(NOT published STREQUAL linked)
        message(FATAL_ERROR "${KOBALT_DEPS}/install is not the dependency set of this tree (${archive} differs): run tools/rebuild-deps.sh")
    endif()
endforeach()
list(TRANSFORM kobalt_engine_archives REPLACE "^${prefix}/" "${KOBALT_DEPS}/install/")
set(prefix "${KOBALT_DEPS}/install")
set(KOBALT_TEST_PNG "${prefix}/lib/libpng16.a")
set(KOBALT_TEST_PNG_INCLUDE "${prefix}/include")

# The runtime assets, the version (source-info.json or Git) and the generated strings.
add_subdirectory("${KOBALT_ROOT}/assets" "${CMAKE_CURRENT_BINARY_DIR}/assets")
set(source "${KOBALT_ROOT}/src")
# The port's own version, the X.Y.Z of a "pocketbook-vX.Y.Z" release: what the updater compares
# with the fork's releases (update/release.h). VERSION is raised with each release.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" KOBALT_PB_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
if(NOT KOBALT_PB_VERSION MATCHES "^[0-9]+[.][0-9]+[.][0-9]+$")
    message(FATAL_ERROR "platforms/pocketbook/VERSION must hold one X.Y.Z line, not \"${KOBALT_PB_VERSION}\"")
endif()

# The generated engine headers, the cache policy, the annotation storage default,
# kobalt_shared_definitions and kobalt_notice_resources, as on the other platforms.
include("${KOBALT_ROOT}/cmake/shared-inputs.cmake")
set(KOBALT_COMMIT "" CACHE STRING "Source commit, passed by the launcher (tools/remote-build-kobalt.sh)")
option(KOBALT_COMMIT_MODIFIED "Source has uncommitted changes" OFF)
if(NOT DEFINED KOBALT_BUILD_NUMBER)
    include("${KOBALT_ROOT}/cmake/source-info.cmake")
    kobalt_build_number("${KOBALT_ROOT}" KOBALT_BUILD_NUMBER)
endif()
configure_file("${source}/support/build_info.h.in" build_info.h @ONLY)

# What the port tells the shared code: its hooks (KOBALT_POCKETBOOK) and its folders.
# KOBALT_POCKETBOOK is shared with upstream's own PocketBook target (src/hosts/pocketbook);
# KOBALT_POCKETBOOK_PORT marks what holds for this port only.
set(port_definitions ${kobalt_shared_definitions} KOBALT_POCKETBOOK=1 KOBALT_POCKETBOOK_PORT=1
    KOBALT_CONFIG_DIR="/mnt/ext1/applications/kobalt/profile"
    KOBALT_SYSTEM_FONT_DIRECTORY="/mnt/ext1/system/fonts")
# -mtune: instruction scheduling for the B288's Cortex-A7 in Kobalt's own code, which still runs
# on any ARMv7. The toolchain file is left alone: its flags key the dependency set and the Qt SDK.
set(port_options -Wall -Wextra -Wno-missing-field-initializers -mtune=cortex-a7)

kobalt_add_core_modules(Qt5)
foreach(module IN LISTS kobalt_compiled_modules kobalt_model)
    get_target_property(kind ${module} TYPE)
    if(kind STREQUAL "INTERFACE_LIBRARY")
        continue()
    endif()
    target_compile_options(${module} PRIVATE ${port_options})
    target_compile_definitions(${module} PRIVATE ${port_definitions})
endforeach()

# Shared sources outside the modules, as cmake/reader_device.cmake collects them.
file(GLOB_RECURSE shared CONFIGURE_DEPENDS "${source}/*.cpp" "${source}/*.h")
list(FILTER shared EXCLUDE REGEX "/src/hosts/")
list(FILTER shared EXCLUDE REGEX "${kobalt_module_sources}")
set(plugin "${CMAKE_CURRENT_SOURCE_DIR}/pbink")
set(host "${CMAKE_CURRENT_SOURCE_DIR}/host")
set(update "${CMAKE_CURRENT_SOURCE_DIR}/update")
set(shelf "${CMAKE_CURRENT_SOURCE_DIR}/shelf")
add_executable(kobalt-pb ${kobalt_widget_objects} ${shared}
    "${source}/hosts/shared/reader_lifecycle_controller.cpp"
    "${source}/hosts/shared/reader_lifecycle_controller.h"
    # Kobalt's Library screen, shared by upstream's hosts, and the list of recently opened books
    # that upstream's own PocketBook host reads from the firmware's library database.
    "${source}/hosts/shared/start_screen.cpp" "${source}/hosts/shared/start_screen.h"
    "${source}/hosts/shared/canvas.h"
    "${source}/hosts/pocketbook/home_progress.cpp" "${source}/hosts/pocketbook/home_progress.h"
    "${host}/main.cpp" "${host}/host.cpp" "${host}/host.h" "${host}/services.cpp" "${host}/services.h"
    # The Library: the host's half, and the plain-Qt half the native tests build.
    "${host}/library.cpp"
    "${shelf}/device_source.cpp" "${shelf}/device_source.h"
    "${shelf}/firmware_states.cpp" "${shelf}/firmware_states.h" "${shelf}/close_route.h"
    "${host}/display.cpp" "${host}/boot_page.cpp" "${host}/boot_page.h"
    "${host}/orientation_sensor.cpp" "${host}/orientation_sensor.h"
    "${host}/sleep_screen_files.cpp" "${host}/sleep_screen_files.h"
    "${host}/explorer_progress.cpp" "${host}/explorer_progress.h" "${host}/epub_cfi.cpp" "${host}/epub_cfi.h"
    "${host}/notes_mirror.cpp" "${host}/notes_mirror.h"
    "${host}/futex_compat.cpp" "${host}/firmware_power.cpp" "${host}/firmware_power.h"
    # Updates from inside the reader: the host's half, and the plain-Qt half the native tests build.
    "${host}/update_service.cpp" "${host}/update_service.h"
    "${update}/release.cpp" "${update}/release.h" "${update}/transfer.cpp" "${update}/transfer.h"
    "${update}/stage.cpp" "${update}/stage.h" "${update}/updater.cpp" "${update}/updater.h"
    "${update}/home_entry.cpp" "${update}/home_entry.h"
    "${plugin}/main.cpp" "${plugin}/pbinkintegration.cpp" "${plugin}/pbinkintegration.h"
    "${plugin}/pbinkscreen.cpp" "${plugin}/pbinkscreen.h" "${plugin}/pbinkevents.cpp" "${plugin}/pbinkevents.h")
target_include_directories(kobalt-pb PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}" "${host}" "${plugin}")
target_include_directories(kobalt-pb SYSTEM PRIVATE "${CRENGINE_SOURCE}/crengine/include" "${CRENGINE_BUILD}"
    "${prefix}/include" "${prefix}/include/harfbuzz" "${prefix}/include/freetype2" "${prefix}/include/fribidi"
    "${PB_SYSROOT}/usr/local/include"
    ${Qt5Gui_PRIVATE_INCLUDE_DIRS} ${Qt5Core_PRIVATE_INCLUDE_DIRS} ${Qt5Widgets_PRIVATE_INCLUDE_DIRS}
    ${Qt5FbSupport_PRIVATE_INCLUDE_DIRS} ${Qt5EventDispatcherSupport_PRIVATE_INCLUDE_DIRS}
    ${Qt5ServiceSupport_PRIVATE_INCLUDE_DIRS} ${Qt5FontDatabaseSupport_PRIVATE_INCLUDE_DIRS})
target_compile_options(kobalt-pb PRIVATE ${port_options} "-iquote${KOBALT_ROOT}" "-iquote${source}")
target_compile_definitions(kobalt-pb PRIVATE ${port_definitions} QT_STATICPLUGIN
    KOBALT_PB_VERSION="${KOBALT_PB_VERSION}")
set_property(SOURCE "${host}/main.cpp" "${host}/host.cpp" "${host}/update_service.cpp" APPEND PROPERTY
    COMPILE_DEFINITIONS KOBALT_VERSION="${KOBALT_VERSION}")

# Notices, acknowledgments and the styling preview samples, as the Kobo build embeds them.
set(qrc "<RCC><qresource prefix=\"/kobalt\">")
foreach(path IN LISTS kobalt_notice_resources)
    file(RELATIVE_PATH alias "${kobalt_notice_base}" "${path}")
    string(APPEND qrc "<file alias=\"${alias}\">${path}</file>")
endforeach()
string(APPEND qrc "</qresource></RCC>")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/notices.qrc" CONTENT "${qrc}" @ONLY)
qt5_add_resources(compiled_resources "${CMAKE_CURRENT_BINARY_DIR}/notices.qrc")
target_sources(kobalt-pb PRIVATE ${compiled_resources})

# As on Kobo and Android: route the engine's glyph loading through Kobalt's wrappers by
# renaming the FreeType calls inside libcrengine.a.
kobalt_prepare_reader_engine(reader-engine engine)
add_dependencies(kobalt-pb reader-engine)
add_dependencies(reader-engine kobalt-local-engine)
add_dependencies(kobalt-pb kobalt-local-engine)

target_link_directories(kobalt-pb PRIVATE "${prefix}/lib" "${PB_SYSROOT}/usr/local/lib")
target_link_libraries(kobalt-pb PRIVATE ${kobalt_modules}
    Qt5::Widgets Qt5::Network Qt5::Sensors Qt5::Sql
    Qt5::FbSupport Qt5::EventDispatcherSupport Qt5::ServiceSupport Qt5::FontDatabaseSupport
    Qt5::QJpegPlugin Qt5::QGifPlugin
    "${engine}" ${kobalt_engine_archives}
    inkview z dl pthread)
target_link_options(kobalt-pb PRIVATE
    "LINKER:--whole-archive,${prefix}/lib/libfreetype.a,--no-whole-archive")

# Package: binary + runtime assets, ready to copy to applications/kobalt/ on the device. The
# tar.gz is what the USB installers take; the ZIP holds the same files for the updater inside the
# reader, which reads ZIP archives already (kobalt/version tells it which release the files are).
set(package "${CMAKE_CURRENT_BINARY_DIR}/package")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/package-version" CONTENT "${KOBALT_PB_VERSION}\n")
# The name the package shows (cmake/app-name.cmake), for the USB installers, which register it
# on the home screen. It sits beside the icons, outside what the updater stages.
include("${KOBALT_ROOT}/cmake/app-name.cmake")
kobalt_app_name(KOBALT_APP_NAME)
if(KOBALT_APP_NAME STREQUAL "")
    message(FATAL_ERROR "cmake/app-name.cmake gave no app name")
endif()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/package-name" CONTENT "${KOBALT_APP_NAME}\n")
add_custom_target(package
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${package}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${package}/kobalt"
    COMMAND "${CMAKE_STRIP}" -o "${package}/kobalt/kobalt-pb" "$<TARGET_FILE:kobalt-pb>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${KOBALT_ASSETS}" "${package}/kobalt/assets"
    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/device/kobalt.app" "${package}/kobalt.app"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${package}/icons"
    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/device/desktop_app_kobalt.bmp"
            "${CMAKE_CURRENT_SOURCE_DIR}/device/desktop_app_kobalt_f.bmp" "${package}/icons"
    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/tools/install-kobalt.ps1" "${package}/install-kobalt.ps1"
    # CA bundle for TLS (Mozilla's, fetched by the build host); the launcher points OpenSSL at it.
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PB_CACERT}" "${package}/kobalt/cacert.pem"
    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_BINARY_DIR}/package-version" "${package}/kobalt/version"
    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_BINARY_DIR}/package-name" "${package}/name"
    COMMAND "${CMAKE_COMMAND}" -E chdir "${package}" "${CMAKE_COMMAND}" -E tar czf "${CMAKE_CURRENT_BINARY_DIR}/kobalt-pb.tar.gz" -- kobalt kobalt.app icons install-kobalt.ps1 name
    COMMAND "${CMAKE_COMMAND}" -E rm -f "${CMAKE_CURRENT_BINARY_DIR}/kobalt-pb.zip"
    COMMAND "${CMAKE_COMMAND}" -E chdir "${package}" "${CMAKE_COMMAND}" -E tar cf "${CMAKE_CURRENT_BINARY_DIR}/kobalt-pb.zip" --format=zip -- kobalt kobalt.app icons install-kobalt.ps1 name
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    DEPENDS kobalt-pb ${KOBALT_ASSET_INPUTS} VERBATIM)
