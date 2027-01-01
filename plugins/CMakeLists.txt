cmake_minimum_required(VERSION 3.21)

if(CMAKE_HOST_APPLE AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum macOS deployment target (matches Blood's macOS 15.0 floor)")
endif()

project(BloodSoundPlugins VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

if(APPLE)
    enable_language(OBJC OBJCXX)
    set(CMAKE_OBJC_VISIBILITY_PRESET hidden)
    set(CMAKE_OBJCXX_VISIBILITY_PRESET hidden)
    set(BS_DEFAULT_AUV2 ON)
    set(BS_DEFAULT_LV2 OFF)
elseif(UNIX)
    set(BS_DEFAULT_AUV2 OFF)
    set(BS_DEFAULT_LV2 ON)
else()
    set(BS_DEFAULT_AUV2 OFF)
    set(BS_DEFAULT_LV2 OFF)
endif()

option(BS_BUILD_CLAP "Build BloodSound.clap" ON)
option(BS_BUILD_VST3 "Build BloodSound.vst3 (via clap-wrapper + MIT VST3 SDK 3.8.0)" ON)
option(BS_BUILD_AUV2 "Build BloodSound.component AUv2 (macOS only)" ${BS_DEFAULT_AUV2})
option(BS_BUILD_LV2 "Build BloodSound.lv2 (Linux / optional macOS)" ${BS_DEFAULT_LV2})
option(BS_BUILD_STANDALONE "Build opt-in standalone host for Blood Piano (requires RtAudio/RtMidi on Linux)" OFF)
option(BS_BUILD_TESTS "Build silent offline rt_selftest, alloc_watch, and lv2_smoke" ON)
option(BS_BUILD_VST3_VALIDATOR "Build Steinberg VST3 validator from fetched vst3sdk" OFF)

get_filename_component(BS_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(BS_PLUGINS_LIB "${BS_REPO_ROOT}/target/plugins/libbs_plugins.a" CACHE FILEPATH "Path to compiled libbs_plugins staticlib")
set(BS_PLUGINS_INCLUDE "${BS_REPO_ROOT}/target/plugins" CACHE PATH "Directory containing generated bs_plugins.h")
set(BS_PLUGINS_DIST "${BS_REPO_ROOT}/target/plugins/dist" CACHE PATH "Output directory for built plugin bundles")

# Offline SDK overrides (leave empty to fetch pinned immutable SHAs into _deps/).
set(CLAP_SDK_ROOT "" CACHE PATH "Path to free-audio/clap checkout")
set(CLAP_WRAPPER_ROOT "" CACHE PATH "Path to free-audio/clap-wrapper checkout")
set(VST3_SDK_ROOT "" CACHE PATH "Path to steinbergmedia/vst3sdk (3.8.0+ MIT) checkout")
set(AUDIOUNIT_SDK_ROOT "" CACHE PATH "Path to apple/AudioUnitSDK checkout")
set(LV2_SDK_ROOT "" CACHE PATH "Path to lv2/lv2 checkout")

if(NOT EXISTS "${BS_PLUGINS_LIB}")
    message(FATAL_ERROR "Missing ${BS_PLUGINS_LIB}. Run './scripts/sounds plugins-build' or build sounds.plugins first.")
endif()
if(NOT EXISTS "${BS_PLUGINS_INCLUDE}/bs_plugins.h")
    message(FATAL_ERROR "Missing ${BS_PLUGINS_INCLUDE}/bs_plugins.h.")
endif()

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# Helper: populate a pinned git commit SHA without calling add_subdirectory.
macro(bs_fetch_sdk _name _url _sha _out_var)
    if("${${_out_var}}" STREQUAL "")
        FetchContent_Declare(${_name}
            GIT_REPOSITORY "${_url}"
            GIT_TAG "${_sha}"
            GIT_SHALLOW FALSE
            ${ARGN}
        )
        FetchContent_GetProperties(${_name})
        if(NOT ${_name}_POPULATED)
            if(POLICY CMP0169)
                cmake_policy(PUSH)
                cmake_policy(SET CMP0169 OLD)
            endif()
            FetchContent_Populate(${_name})
            if(POLICY CMP0169)
                cmake_policy(POP)
            endif()
        endif()
        set(${_out_var} "${${_name}_SOURCE_DIR}" CACHE PATH "Fetched ${_name}" FORCE)
    endif()
endmacro()

# Pinned immutable commit SHAs (all verified permissive licenses; see PLUGIN-LICENSES.txt).
set(BS_CLAP_SHA "e0657772aac32bb40ab383d9bc2e342ee77aab6a")          # 1.2.11 (MIT)
set(BS_CLAP_WRAPPER_SHA "c3a2531a5e66572b4246fc64271e2103d0de37bb")  # v0.18.0 (MIT)
set(BS_VST3_SHA "9fad9770f2ae8542ab1a548a68c1ad1ac690abe0")          # v3.8.0_build_66 (MIT)
set(BS_AUSDK_SHA "53a9a2008aae7fb1b0a9f093dd523b9b12f6c0d9")         # AudioUnitSDK-1.1.0 (Apache-2.0)
set(BS_LV2_SHA "0bcde338db1c63bbc503b4d1f6d7b55ed43154af")           # v1.18.10 (ISC)

# Stage license notices copied into every output bundle.
set(BS_RES_DIR "${CMAKE_CURRENT_BINARY_DIR}/bundle_resources")
file(MAKE_DIRECTORY "${BS_RES_DIR}" "${BS_PLUGINS_DIST}")
foreach(_notice
    "${BS_REPO_ROOT}/LICENSE"
    "${BS_REPO_ROOT}/THIRD-PARTY-NOTICES.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/PLUGIN-LICENSES.txt"
)
    if(EXISTS "${_notice}")
        file(COPY "${_notice}" DESTINATION "${BS_RES_DIR}")
        file(COPY "${_notice}" DESTINATION "${BS_PLUGINS_DIST}")
    endif()
endforeach()

# Imported Blood staticlib (compiled with --rt-prefix bs_plug_rt).
add_library(bs_plugins_blood STATIC IMPORTED GLOBAL)
set_target_properties(bs_plugins_blood PROPERTIES
    IMPORTED_LOCATION "${BS_PLUGINS_LIB}"
    INTERFACE_INCLUDE_DIRECTORIES "${BS_PLUGINS_INCLUDE}"
)
if(UNIX)
    find_package(Threads REQUIRED)
    set_property(TARGET bs_plugins_blood APPEND PROPERTY
        INTERFACE_LINK_LIBRARIES Threads::Threads m ${CMAKE_DL_LIBS})
elseif(WIN32)
    set_property(TARGET bs_plugins_blood APPEND PROPERTY
        INTERFACE_LINK_LIBRARIES ws2_32 bcrypt userenv ntdll)
endif()

# ---- CLAP + VST3 + AUv2 (+ opt-in Standalone) via clap-wrapper ----
if(BS_BUILD_CLAP OR BS_BUILD_VST3 OR BS_BUILD_AUV2 OR BS_BUILD_STANDALONE)
    bs_fetch_sdk(bs_clap "https://github.com/free-audio/clap.git" "${BS_CLAP_SHA}" CLAP_SDK_ROOT)
    bs_fetch_sdk(bs_clap_wrapper "https://github.com/free-audio/clap-wrapper.git" "${BS_CLAP_WRAPPER_SHA}" CLAP_WRAPPER_ROOT)

    if(BS_BUILD_VST3 OR BS_BUILD_VST3_VALIDATOR)
        bs_fetch_sdk(bs_vst3sdk "https://github.com/steinbergmedia/vst3sdk.git" "${BS_VST3_SHA}" VST3_SDK_ROOT
            GIT_SUBMODULES base cmake pluginterfaces public.sdk
            GIT_SUBMODULES_RECURSE FALSE)
    endif()
    if(APPLE AND BS_BUILD_AUV2)
        bs_fetch_sdk(bs_ausdk "https://github.com/apple/AudioUnitSDK.git" "${BS_AUSDK_SHA}" AUDIOUNIT_SDK_ROOT)
    endif()

    set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES OFF CACHE BOOL "" FORCE)
    set(CLAP_WRAPPER_BUILD_AAX OFF CACHE BOOL "" FORCE)
    set(CLAP_WRAPPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(CLAP_WRAPPER_BUILD_AUV2 ${BS_BUILD_AUV2} CACHE BOOL "" FORCE)
    set(CLAP_WRAPPER_BUILD_STANDALONE ${BS_BUILD_STANDALONE} CACHE BOOL "" FORCE)
    set(CLAP_WRAPPER_COPY_AFTER_BUILD OFF CACHE BOOL "" FORCE)
    add_subdirectory("${CLAP_WRAPPER_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/clap-wrapper" EXCLUDE_FROM_ALL)
    # On Linux/Windows, bind clap_entry directly so BloodSound.vst3 does not need
    # to export clap_entry. (On macOS, auv2-build-helper shares this static lib
    # to dlopen BloodSound.clap, so macOS keeps _clap_entry in exports_vst3.exp.)
    if(NOT APPLE AND TARGET clap-wrapper-shared-detail)
        target_compile_definitions(clap-wrapper-shared-detail PRIVATE STATICALLY_LINKED_CLAP_ENTRY=1)
    endif()

    add_library(bs_clap_impl STATIC clap/bs_clap.c)
    target_include_directories(bs_clap_impl PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/clap"
        "${BS_PLUGINS_INCLUDE}"
    )
    target_link_libraries(bs_clap_impl PUBLIC clap clap-wrapper-extensions bs_plugins_blood)
    if(MSVC)
        target_compile_options(bs_clap_impl PRIVATE /W4 /WX /D_CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(bs_clap_impl PRIVATE -Wall -Wextra -Werror -fvisibility=hidden)
    endif()

    set(BS_FORMATS CLAP)
    if(BS_BUILD_VST3)
        list(APPEND BS_FORMATS VST3)
    endif()
    if(APPLE AND BS_BUILD_AUV2)
        list(APPEND BS_FORMATS AUV2)
    endif()

    set(BS_SA_ARGS "")
    if(BS_BUILD_STANDALONE)
        set(BS_SA_ARGS STANDALONE_CONFIGURATIONS
            "standalone_piano" "Blood Piano" "ly.anoma.blood-sound.piano")
    endif()

    # Omit AUV2_MANUFACTURER_CODE so clap-wrapper probes BloodSound.clap's
    # clap.plugin-factory-info-as-auv2.draft0 factory and emits all 25 AUv2 entries.
    make_clapfirst_plugins(
        TARGET_NAME blood_sound
        IMPL_TARGET bs_clap_impl
        OUTPUT_NAME "BloodSound"
        ENTRY_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/clap/bs_clap_entry.cpp"
        BUNDLE_IDENTIFIER "ly.anoma.blood-sound"
        BUNDLE_VERSION "${PROJECT_VERSION}"
        COPY_AFTER_BUILD FALSE
        WINDOWS_FOLDER_VST3 TRUE
        PLUGIN_FORMATS ${BS_FORMATS}
        ASSET_OUTPUT_DIRECTORY "${BS_PLUGINS_DIST}"
        RESOURCE_DIRECTORY "${BS_RES_DIR}"
        ${BS_SA_ARGS}
    )

    # Tighten exported symbols so only each format's entry point is visible.
    if(TARGET blood_sound_clap)
        if(APPLE)
            target_link_options(blood_sound_clap PRIVATE
                "-Wl,-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/cmake/exports_clap.exp")
        elseif(UNIX)
            # -z nodelete keeps Blood's pthread_key thread-exit destructor mapped when
            # host worker threads outlive dlclose().
            target_link_options(blood_sound_clap PRIVATE
                "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/cmake/exports_clap.map"
                "-Wl,--no-undefined"
                "-Wl,-z,nodelete")
        endif()
    endif()

    if(TARGET blood_sound_vst3)
        if(UNIX AND NOT APPLE)
            # Copy license notices into the Linux VST3 bundle's Contents/Resources/.
            add_custom_command(TARGET blood_sound_vst3 POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory "${BS_PLUGINS_DIST}/BloodSound.vst3/Contents/Resources"
                COMMAND ${CMAKE_COMMAND} -E copy_directory "${BS_RES_DIR}" "${BS_PLUGINS_DIST}/BloodSound.vst3/Contents/Resources"
            )
            target_link_options(blood_sound_vst3 PRIVATE
                "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/cmake/exports_vst3.map"
                "-Wl,-z,nodelete")
        elseif(APPLE)
            target_link_options(blood_sound_vst3 PRIVATE
                "-Wl,-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/cmake/exports_vst3.exp")
        endif()
    endif()

    if(APPLE AND TARGET blood_sound_auv2)
        add_custom_command(TARGET blood_sound_auv2 POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${BS_PLUGINS_DIST}/BloodSound.component/Contents/Resources"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${BS_RES_DIR}" "${BS_PLUGINS_DIST}/BloodSound.component/Contents/Resources"
        )
        target_link_options(blood_sound_auv2 PRIVATE
            "-Wl,-unexported_symbol,_bs_plugin_*"
            "-Wl,-unexported_symbol,_bs_plug_rt_*")
    endif()

    if(BS_BUILD_TESTS AND UNIX)
        add_executable(rt_selftest tests/rt_selftest.c)
        target_link_libraries(rt_selftest PRIVATE clap Threads::Threads m ${CMAKE_DL_LIBS})
        target_compile_options(rt_selftest PRIVATE -Wall -Wextra -Werror)

        if(NOT APPLE)
            add_library(bs_alloc_watch SHARED tests/alloc_watch.c)
            target_link_libraries(bs_alloc_watch PRIVATE ${CMAKE_DL_LIBS})
            target_compile_options(bs_alloc_watch PRIVATE -Wall -Wextra -Werror)
            set_target_properties(bs_alloc_watch PROPERTIES OUTPUT_NAME "bs_alloc_watch")
        endif()
    endif()
endif()

# ---- LV2 (pure C11 wrapper + pure C11 TTL generator, zero Python) ----
if(BS_BUILD_LV2 AND UNIX)
    bs_fetch_sdk(bs_lv2 "https://github.com/lv2/lv2.git" "${BS_LV2_SHA}" LV2_SDK_ROOT)

    set(BS_LV2_BUNDLE "${BS_PLUGINS_DIST}/BloodSound.lv2")
    if(APPLE)
        set(BS_LV2_BIN "BloodSound.dylib")
    else()
        set(BS_LV2_BIN "BloodSound.so")
    endif()

    add_executable(bs_lv2_gen_ttl lv2/bs_lv2_gen_ttl.c)
    target_link_libraries(bs_lv2_gen_ttl PRIVATE bs_plugins_blood)
    target_compile_options(bs_lv2_gen_ttl PRIVATE -Wall -Wextra -Werror)

    add_library(blood_sound_lv2 MODULE lv2/bs_lv2.c)
    target_include_directories(blood_sound_lv2 PRIVATE "${LV2_SDK_ROOT}/include")
    target_link_libraries(blood_sound_lv2 PRIVATE bs_plugins_blood)
    target_compile_options(blood_sound_lv2 PRIVATE -Wall -Wextra -Werror -fvisibility=hidden)
    set_target_properties(blood_sound_lv2 PROPERTIES
        PREFIX ""
        OUTPUT_NAME "BloodSound"
        LIBRARY_OUTPUT_DIRECTORY "${BS_LV2_BUNDLE}"
    )
    if(APPLE)
        set_target_properties(blood_sound_lv2 PROPERTIES SUFFIX ".dylib")
        target_link_options(blood_sound_lv2 PRIVATE
            "-Wl,-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/cmake/exports_lv2.exp")
    else()
        set_target_properties(blood_sound_lv2 PROPERTIES SUFFIX ".so")
        target_link_options(blood_sound_lv2 PRIVATE
            "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/cmake/exports_lv2.map"
            "-Wl,--no-undefined"
            "-Wl,-z,nodelete")
    endif()

    add_dependencies(blood_sound_lv2 bs_lv2_gen_ttl)
    add_custom_command(TARGET blood_sound_lv2 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${BS_LV2_BUNDLE}"
        COMMAND $<TARGET_FILE:bs_lv2_gen_ttl> "${BS_LV2_BUNDLE}" "${BS_LV2_BIN}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${BS_RES_DIR}" "${BS_LV2_BUNDLE}"
    )

    if(BS_BUILD_TESTS)
        add_executable(lv2_smoke tests/lv2_smoke.c)
        target_include_directories(lv2_smoke PRIVATE "${LV2_SDK_ROOT}/include")
        target_link_libraries(lv2_smoke PRIVATE m ${CMAKE_DL_LIBS})
        target_compile_options(lv2_smoke PRIVATE -Wall -Wextra -Werror)
    endif()
endif()

# ---- Optional: Steinberg VST3 offline validator ----
if(BS_BUILD_VST3_VALIDATOR AND NOT "${VST3_SDK_ROOT}" STREQUAL "")
    set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
    set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)
    set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
    set(SMTG_CREATE_MODULEINFO OFF CACHE BOOL "" FORCE)
    set(SMTG_ENABLE_TARGET_VARS_LOG OFF CACHE BOOL "" FORCE)
    set(SMTG_BUILD_UNIVERSAL_BINARY OFF CACHE BOOL "" FORCE)
    add_subdirectory("${VST3_SDK_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/vst3sdk-build" EXCLUDE_FROM_ALL)
    if(NOT TARGET validator)
        set(SDK_ROOT "${VST3_SDK_ROOT}")
        if(APPLE)
            set(SMTG_MAC ON)
        elseif(WIN32)
            set(SMTG_WIN ON)
        else()
            set(SMTG_LINUX ON)
        endif()
        if(NOT COMMAND smtg_target_codesign)
            function(smtg_target_codesign _t)
            endfunction()
        endif()
        if(NOT COMMAND smtg_target_setup_universal_binary)
            function(smtg_target_setup_universal_binary _t)
            endfunction()
        endif()
        add_subdirectory("${VST3_SDK_ROOT}/public.sdk/samples/vst-hosting/validator"
                         "${CMAKE_CURRENT_BINARY_DIR}/vst3-validator" EXCLUDE_FROM_ALL)
    endif()
endif()
