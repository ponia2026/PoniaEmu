include(PegasusTargetPlatform)
include(PegasusQtUtils)

set(USE_SDL2 OFF CACHE INTERNAL "")


add_library(pegasus-backend
    AppSettings.cpp
    AppSettings.h
    Backend.cpp
    Backend.h
    BiosFolder.cpp
    BiosFolder.h
    CliArgs.h
    FrontendLayer.cpp
    FrontendLayer.h
    IdentService.cpp
    IdentService.h
    Log.cpp
    Log.h
    Paths.cpp
    Paths.h
    PegasusAssets.cpp
    PegasusAssets.h
    ProcessLauncher.cpp
    ProcessLauncher.h
    ScriptRunner.cpp
    ScriptRunner.h
)

add_subdirectory(imggen)
add_subdirectory(parsers)
add_subdirectory(model)
add_subdirectory(platform)
add_subdirectory(providers)
add_subdirectory(types)
add_subdirectory(utils)

target_include_directories(pegasus-backend PUBLIC
    "${PROJECT_SOURCE_DIR}/thirdparty"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)
target_include_directories(pegasus-backend PRIVATE "${PROJECT_SOURCE_DIR}/src/libretro-host")

pegasus_require_qt(COMPONENTS
    Qml
    Quick
    Multimedia
    Network
    Sql
    Svg
)
target_link_libraries(pegasus-backend PUBLIC
    Qt::Qml
    Qt::Quick
    Qt::Multimedia
    Qt::Network
    Qt::Sql
    Qt::Svg
    SortFilterProxyModel
)

# zlib: unpack the Libretro core packages downloaded on first run (model/cores/CoreInstaller)
find_package(ZLIB REQUIRED)
target_link_libraries(pegasus-backend PRIVATE ZLIB::ZLIB)

# Android: the cores that go with the APK are one compressed 7z, unpacked at the first start (model/cores/CorePack). The player's own
# archive reader and the LZMA decoder it uses (both in src/libretro-host) do that, so the same code is not written twice.
if(PEGASUS_ON_ANDROID)
    target_sources(pegasus-backend PRIVATE "${PROJECT_SOURCE_DIR}/src/libretro-host/archive.cpp")
    target_link_libraries(pegasus-backend PRIVATE ponia_lzma)
endif()

# ROM identification: PoniaIdent (https://github.com/ponia2026/PoniaIdent). It is fetched here at configure time and linked as a
# library, never copied into this tree (the dependency goes one way only: PoniaIdent -> PoniaEmu). Turn it off for a build that
# has no network or git; the program then behaves as it did before (see IdentService).
option(PONIA_ENABLE_IDENT "Identify arcade romsets with PoniaIdent (fetches it with git while configuring)" ON)
if(PONIA_ENABLE_IDENT)
    include(FetchContent)
    FetchContent_Declare(poniaident
        GIT_REPOSITORY https://github.com/ponia2026/PoniaIdent.git
        GIT_TAG        v1.0.0-rc12   # 0a05b88; L0 + L1 through resolve_core, the metadata core fields (METADATA.md), dependency_needs, may_rewrite, the L3 results table
        SOURCE_SUBDIR  prototype)
    # The library has install rules of its own: `cmake --install` also puts libponiaident.a and its headers under the prefix. They do
    # not belong in this program's package; etc/release/build_linux.sh removes them after the install. (CMAKE_SKIP_INSTALL_RULES does
    # not work here: the parent's install script still includes the library's, which then does not exist, and the install fails.)
    FetchContent_MakeAvailable(poniaident)
    target_link_libraries(pegasus-backend PRIVATE poniaident)
    target_compile_definitions(pegasus-backend PRIVATE PONIA_WITH_IDENT)

    # The platform index (romset -> MAME driver file, 50k lines, about 1.5 MB, facts from MAME 0.289, GPL-2.0-or-later) is tracked in
    # PoniaIdent's own repository, so the checkout above already has it. It is embedded as a resource (no download, no 15 MB answer pack:
    # this program never opens an archive to identify it).
    # The dependency table next to it (romset -> the other romsets it needs, from the same dat, about 0.8 MB) goes in when present.
    set(PONIA_IDENT_INDEX "${poniaident_SOURCE_DIR}/dat/index/romset_to_sourcefile.tsv")
    set(PONIA_IDENT_DEPS "${poniaident_SOURCE_DIR}/dat/index/romset_dependencies.tsv")
    # The system definitions of every EmuELEC release (about 110 kB): the default core of each system of an EmuELEC drive (L0)
    set(PONIA_IDENT_EMUELEC "${poniaident_SOURCE_DIR}/prototype/data/emuelec_systems.tsv")
    if(EXISTS "${PONIA_IDENT_INDEX}")
        set(PONIA_IDENT_QRC_FILES "    <file alias=\"romset_to_sourcefile.tsv\">${PONIA_IDENT_INDEX}</file>\n")
        if(EXISTS "${PONIA_IDENT_DEPS}")
            string(APPEND PONIA_IDENT_QRC_FILES "    <file alias=\"romset_dependencies.tsv\">${PONIA_IDENT_DEPS}</file>\n")
        endif()
        # The real runs of romsets on cores, per build (L3, about 220 kB, grows as more platforms are tested)
        set(PONIA_IDENT_L3 "${poniaident_SOURCE_DIR}/dat/l3/l3_results.tsv")
        if(EXISTS "${PONIA_IDENT_L3}")
            string(APPEND PONIA_IDENT_QRC_FILES "    <file alias=\"l3_results.tsv\">${PONIA_IDENT_L3}</file>\n")
        endif()
        if(EXISTS "${PONIA_IDENT_EMUELEC}")
            string(APPEND PONIA_IDENT_QRC_FILES "    <file alias=\"emuelec_systems.tsv\">${PONIA_IDENT_EMUELEC}</file>\n")
            target_compile_definitions(pegasus-backend PRIVATE PONIA_HAS_IDENT_EMUELEC)
        endif()
        file(WRITE "${CMAKE_BINARY_DIR}/ident/poniaident_index.qrc"
            "<RCC>\n  <qresource prefix=\"/poniaident\">\n${PONIA_IDENT_QRC_FILES}  </qresource>\n</RCC>\n")
        target_sources(pegasus-backend PRIVATE "${CMAKE_BINARY_DIR}/ident/poniaident_index.qrc")
        target_compile_definitions(pegasus-backend PRIVATE PONIA_HAS_IDENT_INDEX)
    else()
        message(WARNING "PoniaIdent platform index not found (${PONIA_IDENT_INDEX}): this build will not identify ROMs")
    endif()
endif()

include(PegasusCommonProps)
pegasus_add_common_props_optimized(pegasus-backend)


# Animated PNG

if(PEGASUS_ENABLE_APNG)
    target_link_libraries(pegasus-backend PUBLIC apng)
endif()


# SDL2

if(USE_SDL2)
    find_package(SDL2 REQUIRED)
    target_include_directories(pegasus-backend PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(pegasus-backend PUBLIC ${SDL2_LIBRARIES})
    target_compile_definitions(pegasus-backend PUBLIC SDL_MAIN_HANDLED)
    message("-- Found SDL2: ${SDL2_INCLUDE_DIRS}")
endif()


# Print config

include(PegasusPrettyPrint)

set(BOX_LINES
    "Power management: ${POWER_IMPL_NAME}"
    "Battery info: ${BATTERY_IMPL_NAME}"
    "Gamepad implementation: ${GAMEPAD_IMPL_NAME}"
    "Animated PNG support: ${PEGASUS_ENABLE_APNG}"
    "Third-party data sources:"
)
list(SORT OPTIONAL_PROVIDERS)
foreach(PROVIDER IN LISTS OPTIONAL_PROVIDERS)
    list(APPEND BOX_LINES "  - ${PROVIDER}")
endforeach()

pegasus_print_box(
    TITLE "Backend Settings"
    CONTENT "${BOX_LINES}"
)
