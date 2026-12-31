cmake_minimum_required(VERSION 3.24)

project(ShowRaceMenuNPC VERSION 2.0.5 LANGUAGES CXX)  # -> ShowRaceMenuNPC.dll

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT MSVC)
    message(FATAL_ERROR "Build with MSVC (Visual Studio 2022 / 2026). Use build.bat or the 'release' preset.")
endif()

# ---------------------------------------------------------------------------
# CommonLibSSE-NG (one DLL for Skyrim SE 1.5.97 and AE 1.6.x)
# ---------------------------------------------------------------------------
set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)

# Source file names recorded in the DLL (asserts, CommonLib's error messages) start at this folder, not at the
# builder's own path (it held the Windows user name). Both slash forms, for our code and CommonLib's.
file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}" SRMNPC_SRC_NATIVE)
add_compile_options("/experimental:deterministic" "/pathmap:${SRMNPC_SRC_NATIVE}=ShowRaceMenuNPC" "/pathmap:${CMAKE_CURRENT_SOURCE_DIR}=ShowRaceMenuNPC")

include(FetchContent)
FetchContent_Declare(
    CommonLibSSE
    GIT_REPOSITORY https://github.com/CharmedBaryon/CommonLibSSE-NG.git
    GIT_TAG        v3.7.0
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(CommonLibSSE)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PatchCommonLib.cmake")  # 0.5.116: Skyrim 1.7 (AE runtime, Address Library format 5); 0.5.117: SkyrimVM::impl +0x10

find_package(spdlog CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(minhook CONFIG REQUIRED)  # function hooks (Probe: GFxValue::ObjectInterface)

include("${commonlibsse_SOURCE_DIR}/cmake/CommonLibSSE.cmake")

# No source file grows past 3000 lines (RealMenu.cpp once had 24000 and nobody could find anything in it): a new part gets a file
# of its own.
file(GLOB_RECURSE SRMNPC_SOURCES src/*.cpp src/*.h)
foreach(SRMNPC_FILE ${SRMNPC_SOURCES})
    file(READ "${SRMNPC_FILE}" SRMNPC_TEXT)
    string(REGEX REPLACE "[^\n]+" "" SRMNPC_TEXT "${SRMNPC_TEXT}")
    string(LENGTH "${SRMNPC_TEXT}" SRMNPC_LINES)
    get_filename_component(SRMNPC_NAME "${SRMNPC_FILE}" NAME)
    set(SRMNPC_LIMIT 3000)
    if(SRMNPC_LINES GREATER SRMNPC_LIMIT)
        message(FATAL_ERROR "${SRMNPC_NAME} has ${SRMNPC_LINES} lines (limit ${SRMNPC_LIMIT}) - move a part of it into a file of its own, do not raise the limit")
    endif()
endforeach()

add_commonlibsse_plugin(
    ${PROJECT_NAME}
    NAME "ShowRaceMenu NPC"
    AUTHOR "Byronic"
    VERSION 2.0.5
    USE_ADDRESS_LIBRARY
    SOURCES
        src/main.cpp
        src/Papyrus.cpp
        src/Edit.cpp
        src/Probe.cpp
        src/SculptLines.cpp
        src/Tint.cpp
        src/Menu.cpp
        src/Logging.cpp
        src/RealMenu.cpp
        src/RealMenu/ApplyLook.cpp
        src/RealMenu/BakedParts.cpp
        src/RealMenu/BakedTextures.cpp
        src/RealMenu/BeardBrowColours.cpp
        src/RealMenu/FeetLog.cpp
        src/RealMenu/BodyColour.cpp
        src/RealMenu/BorrowedSliders.cpp
        src/RealMenu/EmptyFace.cpp
        src/RealMenu/FaceShape.cpp
        src/RealMenu/FittedParts.cpp
        src/RealMenu/Followers.cpp
        src/RealMenu/HeadBuild.cpp
        src/RealMenu/LookHold.cpp
        src/RealMenu/LookList.cpp
        src/RealMenu/LooksAndSaves.cpp
        src/RealMenu/MenuCamera.cpp
        src/RealMenu/MenuHooks.cpp
        src/RealMenu/NpcControls.cpp
        src/RealMenu/OriginalLook.cpp
        src/RealMenu/PaintSlotSliders.cpp
        src/RealMenu/PanelEvents.cpp
        src/RealMenu/PartMeshes.cpp
        src/RealMenu/PlayerLook.cpp
        src/RealMenu/PlayerReads.cpp
        src/RealMenu/PresetColours.cpp
        src/RealMenu/PresetPreview.cpp
        src/RealMenu/PresetPrompts.cpp
        src/RealMenu/PresetRace.cpp
        src/RealMenu/RaceMorph.cpp
        src/RealMenu/ResetInMenu.cpp
        src/RealMenu/ResetNpc.cpp
        src/RealMenu/SaveLook.cpp
        src/RealMenu/SessionColours.cpp
        src/RealMenu/SliderFiles.cpp
        src/RealMenu/TintRenders.cpp
        src/RealMenu/TintableTextures.cpp
        src/RealMenu/TriReader.cpp
        src/RealMenu/EnhancerPicker.cpp
        src/RealMenu/UnisexParts.cpp
        src/RealMenu/ExpressionReset.cpp
        src/HairPos.cpp
        src/Anims.cpp
        src/Hotkey.cpp
        src/SkinTrace.cpp
        src/JointFix.cpp
        src/RaceMenuOverlayOptions.cpp
        src/MeshBones.cpp
        src/MoveCheck.cpp
        src/RaceSwitch.cpp
        src/RaceSwitch/BodyLooks.cpp
        src/RaceSwitch/PlayerBones.cpp
        src/RaceSwitch/BodySkins.cpp
        src/RaceSwitch/Erin.cpp
        src/RaceSwitch/MenuSwitch.cpp
        src/RaceSwitch/SaveRecords.cpp
        src/RaceSwitch/TheNewGentleman.cpp
        src/RaceSwitch/Undo.cpp
        src/Status.cpp
        src/Addr.cpp
        src/Skee.cpp
        src/Teleport.cpp
        src/Inventory.cpp
        src/BakedTint.cpp
        src/CleanSave.cpp
        src/PluginLooks.cpp
        src/LookGuard.cpp
        src/LookPack.cpp
        src/ColourStore.cpp
        src/GlobalLooks.cpp
        src/AddOns.cpp
        src/SharePack.cpp
        src/SkinHair.cpp
        src/SkinHorns.cpp
        src/PartColours.cpp
        src/PlainHair.cpp
        src/HairFit.cpp
        src/FacePaints.cpp
        src/PaintsAfterLoad.cpp
        src/RaceList.cpp
        src/BodyLights.cpp
        src/FaceShading.cpp
)

# 0.5.115 (Skyrim 1.7.104): SKSE 2.3.1 loads a plugin on 1.7 only with versionIndependenceEx bit 1 (AddressLibraryV5);
# CommonLib 3.7 writes only bit 0 (Independent = no struct use). Its generated declaration gets 1 | 2 (like skee64 0.5.0 /
# SKSE Menu Framework 3.23); older SKSE builds read bit 0 only.
set(SRMNPC_PLUGIN_FILE "${CMAKE_CURRENT_BINARY_DIR}/__${PROJECT_NAME}Plugin.cpp")
file(READ "${SRMNPC_PLUGIN_FILE}" SRMNPC_PLUGIN_TEXT)
string(REPLACE "SKSE::StructCompatibility::Independent" "static_cast<SKSE::StructCompatibility>(1 | 2)" SRMNPC_PLUGIN_TEXT "${SRMNPC_PLUGIN_TEXT}")
if (NOT SRMNPC_PLUGIN_TEXT MATCHES "1 \\| 2")
    message(FATAL_ERROR "CommonLib's plugin declaration changed - AddressLibraryV5 flag not set")
endif ()
file(WRITE "${SRMNPC_PLUGIN_FILE}" "${SRMNPC_PLUGIN_TEXT}")

target_precompile_headers(${PROJECT_NAME} PRIVATE include/PCH.h)
target_include_directories(${PROJECT_NAME} PRIVATE include src)
find_package(directxtex CONFIG REQUIRED)  # 0.5.19 (0.5.22 back): BakedTint decodes .dds (replacer colours files)
find_package(ZLIB REQUIRED)  # 0.5.102: PluginLooks reads compressed NPC_ records
target_link_libraries(${PROJECT_NAME} PRIVATE nlohmann_json::nlohmann_json minhook::minhook Microsoft::DirectXTex ZLIB::ZLIB)
target_compile_definitions(${PROJECT_NAME} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)

# The lag recorder (Profile.cpp, Probe.cpp's panel counters) pauses threads and reads their stacks: virus scanners can take that
# for malware. Only for finding a lag: -DSRMNPC_LAG_RECORDER=ON, never in a build that is uploaded.
option(SRMNPC_LAG_RECORDER "Build with the lag recorder (not for release)" OFF)
if(SRMNPC_LAG_RECORDER)
    target_sources(${PROJECT_NAME} PRIVATE src/Profile.cpp)
    target_compile_definitions(${PROJECT_NAME} PRIVATE SRMNPC_LAG_RECORDER)
endif()
target_compile_options(${PROJECT_NAME} PRIVATE /permissive- /Zc:preprocessor /EHsc /utf-8 /W4 /wd4100)

# 0.5.132: test program for the plain helpers (include/TextUtil.h), no game code; build.bat runs it after the build
add_executable(ShowRaceMenuNPCTests tests/Tests.cpp)
target_include_directories(ShowRaceMenuNPCTests PRIVATE include)
target_link_libraries(ShowRaceMenuNPCTests PRIVATE Microsoft::DirectXTex nlohmann_json::nlohmann_json)  # MaskImage.h, GlobalLooksCore.h
target_compile_definitions(ShowRaceMenuNPCTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(ShowRaceMenuNPCTests PRIVATE /permissive- /Zc:preprocessor /EHsc /utf-8 /W4)

# Assemble a ready-to-install mod folder in build/<preset>/package
set(PACKAGE_DIR "${CMAKE_BINARY_DIR}/package")
add_custom_command(
    TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${PACKAGE_DIR}/SKSE/Plugins"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "${PACKAGE_DIR}/SKSE/Plugins/"
    # 0.4.284: the vanilla .tri copies (EFM fix, 0.4.245) are no longer shipped (Bethesda files) - kept in
    # Source/Old/EFM Vanilla Meshes 0.4.245; the fix works when they are installed separately
    VERBATIM
)
