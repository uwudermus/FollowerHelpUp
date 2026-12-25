cmake_minimum_required(VERSION 3.21)

project(
    FollowerHelpUp
    VERSION 0.6.0
    DESCRIPTION "SKSE plugin: followers help each other up from bleedout"
    LANGUAGES CXX
)

# Two things are built from this file:
#   fhu_core        what the mod decides, in plain C++ with no type of the
#                   game's in it, so that it can be unit-tested (src/core);
#   FollowerHelpUp  the SKSE plugin: fhu_core plus everything that reads or
#                   changes the game (src/game, src/plugin.cpp).
option(FHU_PLUGIN "Build FollowerHelpUp.dll (needs the CommonLibSSE-NG submodule)" ON)
option(FHU_TEST_DEFEAT "Build the test mod that plays a defeat mod speaking the API (testmod/)" OFF)
option(FHU_TESTS "Build the unit tests of src/core and register them with CTest" ON)

# What every target of ours is compiled with. Other people's code -- whatever
# is included in <angle brackets> -- is compiled with its warnings off: they
# are not ours to fix.
function(fhu_own_target target)
    set_target_properties(
        ${target}
        PROPERTIES CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    )
    if(MSVC)
        target_compile_options(
            ${target}
            PRIVATE
                /W4
                /permissive-
                /utf-8
                /Zc:preprocessor
                /external:anglebrackets
                /external:W0
        )
    endif()
endfunction()

# --- fhu_core ----------------------------------------------------------------
add_library(fhu_core STATIC)
target_sources(
    fhu_core
    PRIVATE
        src/core/Approach.cpp
        src/core/Choose.cpp
        src/core/Distances.cpp
        src/core/DownCamera.cpp
        src/core/FacePoint.cpp
        src/core/Falls.cpp
        src/core/FallenHold.cpp
        src/core/FollowerKey.cpp
        src/core/Glow.cpp
        src/core/HandFade.cpp
        src/core/HelpSide.cpp
        src/core/HelpUp.cpp
        src/core/Outcomes.cpp
        src/core/OwnFall.cpp
        src/core/Partners.cpp
        src/core/PlayClock.cpp
        src/core/Presets.cpp
        src/core/Rearm.cpp
        src/core/SaveData.cpp
        src/core/Settings.cpp
        src/core/Version.cpp
        src/core/Wake.cpp
)
target_include_directories(fhu_core PUBLIC src)
target_compile_definitions(fhu_core PRIVATE FHU_VERSION="${PROJECT_VERSION}")
# The run distances go into the save as JSON text (src/core/Distances.cpp).
find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(fhu_core PRIVATE nlohmann_json::nlohmann_json)
fhu_own_target(fhu_core)

# --- the unit tests ----------------------------------------------------------
if(FHU_TESTS)
    enable_testing()
    find_package(Catch2 3 CONFIG REQUIRED)
    include(Catch)

    add_executable(fhu_tests)
    target_sources(
        fhu_tests
        PRIVATE
            tests/test_approach.cpp
            tests/test_choose.cpp
            tests/test_distances.cpp
            tests/test_down_camera.cpp
            tests/test_face_point.cpp
            tests/test_falls.cpp
            tests/test_fallen_hold.cpp
            tests/test_followerkey.cpp
            tests/test_glow.cpp
            tests/test_hand_fade.cpp
            tests/test_help_side.cpp
            tests/test_helpup.cpp
            tests/test_keys.cpp
            tests/test_outcomes.cpp
            tests/test_own_fall.cpp
            tests/test_pair_end.cpp
            tests/test_pair_refusals.cpp
            tests/test_partners.cpp
            tests/test_playclock.cpp
            tests/test_presets.cpp
            tests/test_rearm.cpp
            tests/test_savedata.cpp
            tests/test_settings.cpp
            tests/test_version.cpp
            tests/test_wake.cpp
    )
    target_link_libraries(fhu_tests PRIVATE fhu_core Catch2::Catch2WithMain)
    # One test reads the ini that is shipped and holds it to the defaults in
    # the code.
    target_compile_definitions(
        fhu_tests
        PRIVATE FHU_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets"
    )
    fhu_own_target(fhu_tests)
    catch_discover_tests(fhu_tests)
endif()

# --- the plugin --------------------------------------------------------------
if(FHU_PLUGIN)
    # CommonLibSSE-NG is compiled from the submodule along with the plugin,
    # for Skyrim SE and AE; the libraries it needs come from the vcpkg
    # manifest's "skse-plugin" feature. Its own tests are not ours to build.
    set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
    set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
    set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory(extern/commonlibsse-ng EXCLUDE_FROM_ALL)
    # Where add_commonlibsse_plugin is defined.
    include(extern/commonlibsse-ng/cmake/CommonLibSSE.cmake)

    # The SKSE Menu Framework's SDK is a single header that finds the
    # framework's DLL when the game runs; there is nothing to link. It has no
    # licence of its own, so it is not in this repository.
    set(fhu_menu_sdk "${PROJECT_SOURCE_DIR}/extern/SKSEMenuFramework")
    if(NOT EXISTS "${fhu_menu_sdk}/SKSEMenuFramework.h")
        message(
            FATAL_ERROR
            "SKSEMenuFramework.h is not in ${fhu_menu_sdk}.\n"
            "extern/SKSEMenuFramework/README.md says where to get it."
        )
    endif()

    add_commonlibsse_plugin(
        FollowerHelpUp
        SOURCES
            src/plugin.cpp
            src/game/Acheron.cpp
            src/game/CombatArea.cpp
            src/game/DownCamera.cpp
            src/game/FallenHold.cpp
            src/game/Glow.cpp
            src/game/HandLoad.cpp
            src/game/HelpKey.cpp
            src/game/HelpUp.cpp
            src/game/HelpUpPair.cpp
            src/game/HelpUpRing.cpp
            src/game/Log.cpp
            src/game/Menu.cpp
            src/game/MenuPaint.cpp
            src/game/Outcomes.cpp
            src/game/OwnFall.cpp
            src/game/OwnIds.cpp
            src/game/PairCamera.cpp
            src/game/Partners.cpp
            src/game/Party.cpp
            src/game/PlayerPulse.cpp
            src/game/PlayTime.cpp
            src/game/PlayerDown.cpp
            src/game/Save.cpp
            src/game/Settings.cpp
            src/game/State.cpp
            src/game/PlayerHeal.cpp
            src/game/Tick.cpp
            src/game/RunOrder.cpp
            src/game/Falls.cpp
            src/game/PlayerFall.cpp
            src/game/FoeTurn.cpp
            src/game/RunMode.cpp
    )
    fhu_own_target(FollowerHelpUp)
    target_precompile_headers(FollowerHelpUp PRIVATE src/PCH.h)
    target_include_directories(FollowerHelpUp PRIVATE src)
    target_include_directories(FollowerHelpUp SYSTEM PRIVATE "${fhu_menu_sdk}")
    target_compile_definitions(
        FollowerHelpUp
        PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
    )
    target_link_libraries(FollowerHelpUp PRIVATE fhu_core)

    # A release build leaves its symbols (.pdb) beside the DLL in the build
    # folder -- they are not shipped -- so that an address in a crash log can
    # be traced back to a line of source.
    target_compile_options(FollowerHelpUp PRIVATE "$<$<CONFIG:Release>:/Zi>")
    target_link_options(
        FollowerHelpUp
        PRIVATE "$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>"
    )

    # Never packed with the mod, never released: it plays the other side of the
    # API in MODDING.md, so that it can be tried before any mod speaks it.
    if(FHU_TEST_DEFEAT)
        add_commonlibsse_plugin(
            FHUTestDefeat
            SOURCES testmod/TestDefeat.cpp src/game/Log.cpp
        )
        fhu_own_target(FHUTestDefeat)
        target_precompile_headers(FHUTestDefeat PRIVATE src/PCH.h)
        target_include_directories(FHUTestDefeat PRIVATE src)
        target_compile_definitions(
            FHUTestDefeat
            PRIVATE
                NOMINMAX
                WIN32_LEAN_AND_MEAN
                UNICODE
                _UNICODE
                FHU_LOG_FILE="FHUTestDefeat.log"
        )
        target_compile_options(FHUTestDefeat PRIVATE "$<$<CONFIG:Release>:/Zi>")
        target_link_options(
            FHUTestDefeat
            PRIVATE "$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>"
        )

        # The other side of the API's case B: a mod of consequences.
        add_commonlibsse_plugin(
            FHUTestTaker
            SOURCES testmod/TestTaker.cpp src/game/Log.cpp
        )
        fhu_own_target(FHUTestTaker)
        target_precompile_headers(FHUTestTaker PRIVATE src/PCH.h)
        target_include_directories(FHUTestTaker PRIVATE src)
        target_compile_definitions(
            FHUTestTaker
            PRIVATE
                NOMINMAX
                WIN32_LEAN_AND_MEAN
                UNICODE
                _UNICODE
                FHU_LOG_FILE="FHUTestTaker.log"
        )
        target_compile_options(FHUTestTaker PRIVATE "$<$<CONFIG:Release>:/Zi>")
        target_link_options(
            FHUTestTaker
            PRIVATE "$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>"
        )
    endif()
endif()
