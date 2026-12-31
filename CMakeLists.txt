cmake_minimum_required(VERSION 3.24)
project(RenegadeLevelEdit LANGUAGES C CXX)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "The Level Editor requires MSVC targeting Win32. Configure with -A Win32.")
endif()

# Keep a user-wide vcpkg integration out of the build (and its paths out of the PDB).
set(CMAKE_VS_GLOBALS "VcpkgEnabled=false" "VcpkgEnableManifest=false")

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# VC6 represented wchar_t as unsigned short; keep that ABI and overload set.
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/Zc:wchar_t->)

# Only the official release may update itself: an update would replace a changed copy.
option(LEVELEDIT_OFFICIAL_RELEASE "Build the official release, which can update itself" OFF)

set(DX8_SDK "${CMAKE_SOURCE_DIR}/build/dependencies/directx81/extra-directx8.1")
set(MILES_LIB "${CMAKE_SOURCE_DIR}/build/runtime/mss32.lib")
foreach(required IN ITEMS "${DX8_SDK}/lib/d3dx8.lib" "${MILES_LIB}")
    if(NOT EXISTS "${required}")
        message(FATAL_ERROR "Missing ${required}. Run setup-dependencies.ps1 and prepare-runtime.ps1 first (see BUILDING.md).")
    endif()
endforeach()

# Engine libraries take their source lists from the original VC6 project files.
function(add_legacy_library name project_file)
    get_filename_component(project_dir "${project_file}" DIRECTORY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${project_file}")
    file(STRINGS "${project_file}" entries REGEX "^SOURCE=")
    set(sources)
    foreach(entry IN LISTS entries)
        string(REGEX REPLACE "^SOURCE=" "" source "${entry}")
        string(REPLACE "\"" "" source "${source}")
        string(REPLACE "\\" "/" source "${source}")
        if(source MATCHES "\\.[cC]([pP][pP])?$")
            if(name STREQUAL "wwlib" AND source MATCHES "(gnu_regex\\.c|regexpr\\.cpp)$")
                continue()
            endif()
            list(APPEND sources "${project_dir}/${source}")
        endif()
    endforeach()
    add_library(${name} STATIC ${sources})
    target_include_directories(${name} PRIVATE "${project_dir}" Code/wwlib Code/wwdebug
        Code/WWMath Code/wwsaveload Code/wwutil Code/wwbitpack Code/wwnet Code/ww3d2
        Code/wwphys Code/WWAudio Code/Combat Code/wwui Code/wwtranslatedb Code/BinkMovie
        Code/SControl Code/wolapi Code third_party/bink third_party/miles
        third_party/directx8 "${DX8_SDK}/include")
    # The editor's engine libraries are built with PARAM_EDITING_ON: it changes
    # definition layouts, so game-built libraries cannot be mixed with the editor.
    target_compile_definitions(${name} PRIVATE WIN32 _WINDOWS WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE MILES_NOFLOAT PARAM_EDITING_ON
        $<$<CONFIG:Debug>:WWDEBUG>)
    target_compile_options(${name} PRIVATE /W3 /MP /Zc:forScope- /Zc:strictStrings-
        /FI${CMAKE_SOURCE_DIR}/Code/compat/directx8_compat.h)
endfunction()

add_legacy_library(wwmath "${CMAKE_SOURCE_DIR}/Code/WWMath/wwmath.dsp")
add_legacy_library(wwbitpack "${CMAKE_SOURCE_DIR}/Code/wwbitpack/wwbitpack.dsp")
add_legacy_library(wwdebug "${CMAKE_SOURCE_DIR}/Code/wwdebug/wwdebug.dsp")
add_legacy_library(wwlib "${CMAKE_SOURCE_DIR}/Code/wwlib/wwlib.dsp")
add_legacy_library(wwsaveload "${CMAKE_SOURCE_DIR}/Code/wwsaveload/wwsaveload.dsp")
add_legacy_library(wwtranslatedb "${CMAKE_SOURCE_DIR}/Code/wwtranslatedb/wwtranslatedb.dsp")
add_legacy_library(wwutil "${CMAKE_SOURCE_DIR}/Code/wwutil/wwutil.dsp")
add_legacy_library(wwnet "${CMAKE_SOURCE_DIR}/Code/wwnet/wwnet.dsp")
add_legacy_library(ww3d2 "${CMAKE_SOURCE_DIR}/Code/ww3d2/ww3d2.dsp")
add_legacy_library(wwphys "${CMAKE_SOURCE_DIR}/Code/wwphys/wwphys.dsp")
add_legacy_library(wwaudio "${CMAKE_SOURCE_DIR}/Code/WWAudio/WWAudio.dsp")
add_legacy_library(wwui "${CMAKE_SOURCE_DIR}/Code/wwui/wwui.dsp")
add_legacy_library(combat "${CMAKE_SOURCE_DIR}/Code/Combat/Combat.dsp")

set(level_edit_project "${CMAKE_SOURCE_DIR}/Code/Tools/LevelEdit/LevelEdit.dsp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${level_edit_project}")
file(STRINGS "${level_edit_project}" level_edit_entries REGEX "^SOURCE=")
set(level_edit_sources)
foreach(entry IN LISTS level_edit_entries)
    string(REGEX REPLACE "^SOURCE=" "" source "${entry}")
    string(REPLACE "\"" "" source "${source}")
    string(REPLACE "\\" "/" source "${source}")
    # TGAToDXT needs a proprietary compressor; VSS is replaced by the Git asset database.
    if(source MATCHES "\\.(cpp|c|rc)$"
            AND NOT source MATCHES "(TGAToDXT\\.cpp|VSSClass\\.cpp|vss_i\\.c)$")
        list(APPEND level_edit_sources "Code/Tools/LevelEdit/${source}")
    endif()
endforeach()

add_executable(LevelEdit WIN32
    ${level_edit_sources}
    Code/Tools/LevelEdit/ProcMapSceneBuilder.cpp
    Code/Tools/LevelEdit/LoadProfiler.cpp
    Code/Tools/LevelEdit/VisCheck.cpp
    Code/Tools/LevelEdit/VisCheckDialog.cpp
    Code/Tools/LevelEdit/AssistantJson.cpp
    Code/Tools/LevelEdit/AssistantNet.cpp
    Code/Tools/LevelEdit/AssistantAgent.cpp
    Code/Tools/LevelEdit/AssistantTools.cpp
    Code/Tools/LevelEdit/AssistantClaudeCode.cpp
    Code/Tools/LevelEdit/AssistantPage.cpp
    Code/Tools/LevelEdit/EditorCollab.cpp
    Code/Tools/LevelEdit/EditorCollabData.cpp
    Code/Tools/LevelEdit/EditorCollabNet.cpp
    Code/Tools/LevelEdit/EditorCollabWindow.cpp
    Code/Tools/ProcMap/ProcMap.cpp
    Code/ww3d2/meshmdlio.cpp
    Code/ww3d2/vertmaterial.cpp
    Code/Tools/LevelEdit/ProcMapEditorStubs.cpp
    Code/Commando/datasafe.cpp)
set_property(TARGET LevelEdit PROPERTY MFC_FLAG 1)
target_precompile_headers(LevelEdit PRIVATE Code/Tools/LevelEdit/stdafx.h)
target_include_directories(LevelEdit PRIVATE
    Code Code/Tools/LevelEdit Code/Commando Code/wwui Code/Combat Code/wwdebug Code/WWMath
    Code/Tools/ProcMap
    Code/ww3d2 Code/wwphys Code/wwlib Code/WWAudio Code/wwsaveload
    Code/wwnet Code/wwtranslatedb Code/wwbitpack Code/wwutil
    third_party/miles third_party/directx8 "${DX8_SDK}/include")
target_compile_definitions(LevelEdit PRIVATE WIN32 _WINDOWS PARAM_EDITING_ON
    PUBLIC_EDITOR_VER RENEGADE_LEVEL_EDITOR PROCMAP_ENABLE_MESH_SAVE
    DIRECT3D_VERSION=0x0800
    _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE MILES_NOFLOAT)
target_compile_options(LevelEdit PRIVATE /W3 /MP /Zc:forScope- /Zc:strictStrings-
    /FI${CMAKE_SOURCE_DIR}/Code/compat/directx8_compat.h)
target_link_libraries(LevelEdit PRIVATE combat ww3d2 wwbitpack imagehlp dbghelp
    wwtranslatedb wwnet ws2_32 wwaudio wwdebug wwmath wwphys wwlib winmm vfw32
    wwutil wwsaveload wwui shlwapi version dxguid dinput8
    "${MILES_LIB}" "${DX8_SDK}/lib/d3dx8.lib"
    user32 gdi32 comdlg32 advapi32 ole32 oleaut32 uuid shell32 comctl32
    legacy_stdio_definitions winhttp crypt32 delayimp)
if(LEVELEDIT_OFFICIAL_RELEASE)
    target_compile_definitions(LevelEdit PRIVATE EDITOR_RELEASE_BUILD=1)
endif()
set_source_files_properties(Code/Tools/ProcMap/ProcMap.cpp Code/ww3d2/meshmdlio.cpp
    Code/ww3d2/vertmaterial.cpp
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# The historical D3DX objects need SafeSEH off; large levels need more than 2 GB.
# mss32.dll is delay-loaded so a portable copy can use the one in the game folder.
target_link_options(LevelEdit PRIVATE /NODEFAULTLIB:libci.lib /SAFESEH:NO /MAP /DEBUG /LARGEADDRESSAWARE /DELAYLOAD:mss32.dll)
set_target_properties(LevelEdit PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Lists the scripts of TT's scripts.dll for the editor. Its address is fixed on purpose.
add_executable(ScriptReader WIN32 Code/Tools/LevelEdit/ScriptReader/ScriptReader.cpp)
target_compile_options(ScriptReader PRIVATE /W4 /EHsc)
target_link_libraries(ScriptReader PRIVATE shell32)
target_link_options(ScriptReader PRIVATE /BASE:0x400000 /FIXED /DYNAMICBASE:NO)
set_target_properties(ScriptReader PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_dependencies(LevelEdit ScriptReader)
