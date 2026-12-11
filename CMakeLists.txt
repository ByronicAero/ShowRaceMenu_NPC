cmake_minimum_required(VERSION 3.24)

project(ShowRaceMenuNPC VERSION 0.5.95 LANGUAGES CXX)  # -> ShowRaceMenuNPC.dll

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

include(FetchContent)
FetchContent_Declare(
    CommonLibSSE
    GIT_REPOSITORY https://github.com/CharmedBaryon/CommonLibSSE-NG.git
    GIT_TAG        v3.7.0
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(CommonLibSSE)

find_package(spdlog CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(minhook CONFIG REQUIRED)  # function hooks (Probe: GFxValue::ObjectInterface)

include("${commonlibsse_SOURCE_DIR}/cmake/CommonLibSSE.cmake")

add_commonlibsse_plugin(
    ${PROJECT_NAME}
    NAME "ShowRaceMenu NPC"
    AUTHOR "Byronic"
    VERSION 0.5.95
    USE_ADDRESS_LIBRARY
    SOURCES
        src/main.cpp
        src/Papyrus.cpp
        src/Edit.cpp
        src/Probe.cpp
        src/Tint.cpp
        src/Menu.cpp
        src/Logging.cpp
        src/RealMenu.cpp
        src/HairPos.cpp
        src/Anims.cpp
        src/Hotkey.cpp
        src/Profile.cpp
        src/SkinTrace.cpp
        src/RaceSwitch.cpp
        src/Status.cpp
        src/Addr.cpp
        src/Teleport.cpp
        src/Inventory.cpp
        src/BakedTint.cpp
        src/AutoSave.cpp
)

target_precompile_headers(${PROJECT_NAME} PRIVATE include/PCH.h)
target_include_directories(${PROJECT_NAME} PRIVATE include src)
find_package(directxtex CONFIG REQUIRED)  # 0.5.19 (0.5.22 back): BakedTint decodes .dds (replacer colours files)
target_link_libraries(${PROJECT_NAME} PRIVATE nlohmann_json::nlohmann_json minhook::minhook Microsoft::DirectXTex)
target_compile_definitions(${PROJECT_NAME} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(${PROJECT_NAME} PRIVATE /permissive- /Zc:preprocessor /EHsc /utf-8 /W4 /wd4100)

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
