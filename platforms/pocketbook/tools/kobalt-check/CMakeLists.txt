# Kobalt's third-party dependencies built with the PocketBook toolchain into the shared
# dependency cache at configure time (dependencies/cache.cmake). tools/rebuild-deps.sh
# configures this project and copies the published set to KOBALT_DEPS, the paths the static
# Qt is built against and the application build links through.
# It selects the same set as platforms/pocketbook/CMakeLists.txt: the same toolchain file,
# KOBALT_QT_MAJOR and KOBALT_POCKETBOOK_PORT. Started as the port's feasibility check
# (doc/pocketbook-notes.md); the compile check went when the application build took over.
cmake_minimum_required(VERSION 3.22)
project(KobaltPocketBookCheck LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(KOBALT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../.." CACHE PATH "Kobalt source tree (this repository)")
# Normalised: the same file under two spellings is "multiple rules" to ninja.
get_filename_component(KOBALT_ROOT "${KOBALT_ROOT}" ABSOLUTE)
set(KOBALT_QT_MAJOR 5)
# The Qt SDK is part of the set's identity.
find_package(Qt5 REQUIRED COMPONENTS Core Gui Widgets Network Sql Sensors)
# The set includes libpng (dependencies/cache.cmake), which the static Qt links too.
set(KOBALT_POCKETBOOK_PORT ON)
include("${KOBALT_ROOT}/dependencies/cache.cmake")
kobalt_dependencies()
