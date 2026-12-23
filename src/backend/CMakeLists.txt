include(PegasusTargetPlatform)
include(PegasusQtUtils)

set(USE_SDL2 OFF CACHE INTERNAL "")


add_library(pegasus-backend
    AppSettings.cpp
    AppSettings.h
    Backend.cpp
    Backend.h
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
        GIT_TAG        v1.0.0-rc2   # d3c910d; rc1 lacks the full MAME switch, so it must not be used
        SOURCE_SUBDIR  prototype)
    # The library has install rules of its own: `cmake --install` also puts libponiaident.a and its headers under the prefix. They do
    # not belong in this program's package; etc/release/build_linux.sh removes them after the install. (CMAKE_SKIP_INSTALL_RULES does
    # not work here: the parent's install script still includes the library's, which then does not exist, and the install fails.)
    FetchContent_MakeAvailable(poniaident)
    target_link_libraries(pegasus-backend PRIVATE poniaident)
    target_compile_definitions(pegasus-backend PRIVATE PONIA_WITH_IDENT)

    # The answer pack (MAME 0.289 and MAME 2003-Plus facts, CC BY-SA 4.0, terms in PACK-LICENSE.md of that release) is not in this
    # repository. It is fetched once into the build folder, checked against its SHA-256 and embedded as a resource.
    set(PONIA_IDENT_PACK_URL "https://github.com/ponia2026/PoniaIdent/releases/download/pack-arcade-mame0289-r1/poniaident-arcade.pidb")
    set(PONIA_IDENT_PACK_SHA256 "3d5f70eb476aa567c9862a224ae89024d18ec297082a01eed558b51f03c8b125")
    set(PONIA_IDENT_PACK "${CMAKE_BINARY_DIR}/ident/poniaident-arcade.pidb")
    if(NOT EXISTS "${PONIA_IDENT_PACK}")
        file(DOWNLOAD "${PONIA_IDENT_PACK_URL}" "${PONIA_IDENT_PACK}"
            EXPECTED_HASH SHA256=${PONIA_IDENT_PACK_SHA256}
            TLS_VERIFY ON
            STATUS PONIA_IDENT_PACK_STATUS)
        list(GET PONIA_IDENT_PACK_STATUS 0 PONIA_IDENT_PACK_CODE)
        if(NOT PONIA_IDENT_PACK_CODE EQUAL 0)
            file(REMOVE "${PONIA_IDENT_PACK}")
            message(WARNING "PoniaIdent answer pack not available (${PONIA_IDENT_PACK_STATUS}): this build will not identify ROMs")
        endif()
    endif()
    if(EXISTS "${PONIA_IDENT_PACK}")
        file(WRITE "${CMAKE_BINARY_DIR}/ident/poniaident_pack.qrc"
            "<RCC>\n  <qresource prefix=\"/poniaident\">\n    <file alias=\"poniaident-arcade.pidb\">${PONIA_IDENT_PACK}</file>\n  </qresource>\n</RCC>\n")
        target_sources(pegasus-backend PRIVATE "${CMAKE_BINARY_DIR}/ident/poniaident_pack.qrc")
        target_compile_definitions(pegasus-backend PRIVATE PONIA_HAS_IDENT_PACK)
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
