# Player owns its module declarations in dynamic and static builds. Publish
# the declared catalogue and required subset for integrators.
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/PlayerStaticModules.cmake")
set(_player_runtime_modules "")
set(_player_required_runtime_modules "")
foreach (_module IN LISTS PLAYER_STATIC_MODULES)
    list(APPEND _player_runtime_modules "${PLAYER_STATIC_MODULE_${_module}_RUNTIME_TARGET}")
    if (PLAYER_STATIC_MODULE_${_module}_REQUIRED)
        list(APPEND _player_required_runtime_modules "${PLAYER_STATIC_MODULE_${_module}_RUNTIME_TARGET}")
    endif ()
endforeach ()
set_property(GLOBAL PROPERTY PLAYER_RUNTIME_MODULES "${_player_runtime_modules}")
set_property(GLOBAL PROPERTY PLAYER_REQUIRED_RUNTIME_MODULES "${_player_required_runtime_modules}")

# The default rasterizer follows the providers in this build. The generated
# configuration header and the installed Player.ini share this value.
set(_player_rasterizers "")
foreach (_backend IN ITEMS SdlGpu GL WebGPU)
    if (TARGET CK${_backend}Rasterizer)
        if (_backend STREQUAL "GL")
            list(APPEND _player_rasterizers opengl)
        else ()
            string(TOLOWER "${_backend}" _name)
            list(APPEND _player_rasterizers "${_name}")
        endif ()
    endif ()
endforeach ()
# Standalone Windows components use the providers shipped by Ballanced.
# A superproject or static build supplies its own target catalogue.
if (WIN32 AND PLAYER_IS_TOP_LEVEL AND NOT BALLANCE_BUILD_STATIC AND NOT _player_rasterizers)
    set(_player_rasterizers sdlgpu opengl)
endif ()
list(LENGTH _player_rasterizers _count)
if (_count GREATER 1)
    set(_player_default_rasterizer auto)
elseif (_count)
    set(_player_default_rasterizer "${_player_rasterizers}")
else ()
    set(_player_default_rasterizer null)
    set(_player_rasterizers null)
endif ()
list(JOIN _player_rasterizers "\", \"" _player_choices)

set(_player_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")

configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/config.h.in"
        "${_player_generated_dir}/PlayerBuildConfig.h"
        @ONLY
)

if (WIN32)
    configure_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/PlayerVersion.rc.in"
            "${_player_generated_dir}/PlayerVersion.generated.rc"
            @ONLY
    )

    set(_player_resource_file "${CMAKE_CURRENT_SOURCE_DIR}/Player.rc")
    set_source_files_properties("${_player_resource_file}" PROPERTIES
            COMPILE_DEFINITIONS "PLAYER_ICON_PATH=\"${PLAYER_SOURCE_DIR}/Player.ico\";PLAYER_USE_GENERATED_VERSION_RC=1"
    )
endif ()

set(PLAYER_HEADERS
        StaticPlugins.h
        GamePlayer.h
        GameConfig.h
        GameData.h
        Utf8Path.h
        UserLayout.h
        PlayerOptions.h
        PlayerSdlShortcuts.h
        ScriptUtils.h
        CmdlineParser.h
        IniFile.h
        Logger.h
        Utils.h
)

set(PLAYER_SOURCES
        Player.cpp
        GamePlayer.cpp
        HostApi.cpp
        Installation.cpp
        GameConfig.cpp
        GameData.cpp
        UserLayout.cpp
        PlayerOptions.cpp
        PlayerSdlShortcuts.cpp
        Hotfix.cpp
        CmdlineParser.cpp
        IniFile.cpp
        Logger.cpp
        Utils.cpp
)

if (WIN32)
    list(APPEND PLAYER_SOURCES "${_player_resource_file}")
endif ()

if (BALLANCE_BUILD_STATIC)
    list(APPEND PLAYER_SOURCES StaticPlugins.cpp)

    set(PLAYER_STATIC_PLUGIN_DECLARATIONS "")
    set(PLAYER_STATIC_PLUGIN_ENTRIES "")
    foreach (_player_static_module IN LISTS PLAYER_STATIC_MODULES)
        set(_player_static_module_prefix "PLAYER_STATIC_MODULE_${_player_static_module}")
        set(_player_static_macro "${${_player_static_module_prefix}_COMPILE_DEFINITION}")
        set(_player_static_name "${${_player_static_module_prefix}_DISPLAY_NAME}")
        set(_player_static_info_count "${${_player_static_module_prefix}_GET_INFO_COUNT}")
        set(_player_static_info "${${_player_static_module_prefix}_GET_INFO}")
        set(_player_static_reader "${${_player_static_module_prefix}_GET_READER}")
        set(_player_static_register "${${_player_static_module_prefix}_REGISTER_DECLARATIONS}")

        if (${_player_static_module_prefix}_LINK_ONLY)
            continue()
        endif ()

        string(APPEND PLAYER_STATIC_PLUGIN_DECLARATIONS
                "#if defined(${_player_static_macro})\n")
        if (_player_static_info_count)
            string(APPEND PLAYER_STATIC_PLUGIN_DECLARATIONS
                    "extern int ${_player_static_info_count}();\n")
        endif ()
        string(APPEND PLAYER_STATIC_PLUGIN_DECLARATIONS
                "extern CKPluginInfo *${_player_static_info}(int);\n")
        if (_player_static_reader)
            string(APPEND PLAYER_STATIC_PLUGIN_DECLARATIONS
                    "extern CKDataReader *${_player_static_reader}(int);\n")
        endif ()
        if (_player_static_register)
            string(APPEND PLAYER_STATIC_PLUGIN_DECLARATIONS
                    "extern void ${_player_static_register}(XObjectDeclarationArray *);\n")
        endif ()
        string(APPEND PLAYER_STATIC_PLUGIN_DECLARATIONS "#endif\n\n")

        foreach (_callback IN ITEMS
                _player_static_info_count
                _player_static_info
                _player_static_reader
                _player_static_register)
            if (NOT ${_callback})
                set(${_callback}_value NULL)
            else ()
                set(${_callback}_value "${${_callback}}")
            endif ()
        endforeach ()

        string(APPEND PLAYER_STATIC_PLUGIN_ENTRIES
                "#if defined(${_player_static_macro})\n"
                "    {\"${_player_static_name}\", ${_player_static_info_count_value}, ${_player_static_info_value}, ${_player_static_reader_value}, ${_player_static_register_value}},\n"
                "#endif\n")
    endforeach ()

    configure_file(
            "${CMAKE_CURRENT_LIST_DIR}/StaticPluginRegistry.generated.h.in"
            "${_player_generated_dir}/StaticPluginRegistry.generated.h"
            @ONLY
    )
endif ()

add_executable(${PLAYER_NAME} ${PLAYER_HEADERS} ${PLAYER_SOURCES})
get_property(_webgpu_runtime GLOBAL PROPERTY CKRE_WEBGPU_RUNTIME_FILES)
if (_webgpu_runtime)
    add_custom_command(TARGET ${PLAYER_NAME} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${_webgpu_runtime} "$<TARGET_FILE_DIR:${PLAYER_NAME}>"
        VERBATIM)
endif ()
target_compile_features(${PLAYER_NAME} PRIVATE cxx_std_17)

set_target_properties(${PLAYER_NAME} PROPERTIES
        OUTPUT_NAME ${PLAYER_NAME}
)

if (WIN32)
    set_target_properties(${PLAYER_NAME} PROPERTIES WIN32_EXECUTABLE TRUE)
    if (MSVC)
        target_link_options(${PLAYER_NAME} PRIVATE "/ENTRY:mainCRTStartup")
    endif ()
endif ()

set(_player_ck2_dep CK2)
set(_player_vxmath_dep VxMath)
if (BALLANCE_BUILD_STATIC)
    if (TARGET CK2Static)
        set(_player_ck2_dep CK2Static)
    endif ()
    if (TARGET VxMathStatic)
        set(_player_vxmath_dep VxMathStatic)
    endif ()
endif ()
target_link_libraries(${PLAYER_NAME} PRIVATE ${_player_ck2_dep} ${_player_vxmath_dep})
target_link_libraries(${PLAYER_NAME} PRIVATE SDL3::SDL3)
target_compile_definitions(${PLAYER_NAME} PRIVATE SDL_MAIN_HANDLED BALLANCE_PLAYER_HOST_EXPORTS)
target_include_directories(${PLAYER_NAME} PRIVATE "${PLAYER_INCLUDE_DIR}")
set_target_properties(${PLAYER_NAME} PROPERTIES ENABLE_EXPORTS ON)

if (BALLANCE_BUILD_STATIC)
    target_compile_definitions(${PLAYER_NAME} PRIVATE BALLANCE_STATIC_MODULES)

    set(_ballance_static_module_targets)
    function(_player_add_static_module target_name macro_name required)
        if (TARGET ${target_name})
            list(APPEND _ballance_static_module_targets ${target_name})
            target_compile_definitions(${PLAYER_NAME} PRIVATE "${macro_name}=1")
        elseif (required)
            message(FATAL_ERROR "BALLANCE_BUILD_STATIC requires target ${target_name}")
        endif ()
        set(_ballance_static_module_targets "${_ballance_static_module_targets}" PARENT_SCOPE)
    endfunction()

    foreach (_player_static_module IN LISTS PLAYER_STATIC_MODULES)
        set(_player_static_module_prefix "PLAYER_STATIC_MODULE_${_player_static_module}")
        set(_player_static_target "${${_player_static_module_prefix}_STATIC_TARGET}")
        set(_player_static_macro "${${_player_static_module_prefix}_COMPILE_DEFINITION}")
        set(_player_static_required "${${_player_static_module_prefix}_REQUIRED}")
        _player_add_static_module(
                "${_player_static_target}"
                "${_player_static_macro}"
                "${_player_static_required}"
        )
    endforeach ()

    if (NOT _ballance_static_module_targets)
        message(FATAL_ERROR "BALLANCE_BUILD_STATIC did not find any static module targets")
    endif ()

    target_link_libraries(${PLAYER_NAME} PRIVATE ${_ballance_static_module_targets})
endif ()

set(_player_building_block_hints)
foreach (_interface_target IN ITEMS TT_InterfaceManager_RT TT_InterfaceManager_RTStatic)
    if (TARGET ${_interface_target})
        get_target_property(_interface_source ${_interface_target} SOURCE_DIR)
        get_filename_component(_building_block_root "${_interface_source}" DIRECTORY)
        list(APPEND _player_building_block_hints "${_building_block_root}")
    endif ()
endforeach ()
find_path(PLAYER_BUILDING_BLOCKS_INCLUDE_DIR
        NAMES TT_InterfaceManager_RT/InterfaceManager.h
        HINTS ${_player_building_block_hints}
              "${CMAKE_CURRENT_SOURCE_DIR}/../../NeMo2/Source/BuildingBlocks"
              "${CMAKE_CURRENT_SOURCE_DIR}/../../BuildingBlocks"
        NO_CMAKE_FIND_ROOT_PATH
        DOC "BuildingBlocks source directory providing the TT player interface"
        REQUIRED)

target_include_directories(${PLAYER_NAME} PRIVATE
        "${PLAYER_BUILDING_BLOCKS_INCLUDE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${_player_generated_dir}"
)

set(_player_runtime_dependency_args)
set(_player_sdl_runtime_target "")
if (TARGET SDL3::SDL3-shared)
    set(_player_sdl_runtime_target SDL3::SDL3-shared)
elseif (TARGET SDL3::SDL3)
    get_target_property(_player_sdl_runtime_target SDL3::SDL3 ALIASED_TARGET)
    if (NOT _player_sdl_runtime_target)
        set(_player_sdl_runtime_target SDL3::SDL3)
    endif ()
    get_target_property(_player_sdl_target_type ${_player_sdl_runtime_target} TYPE)
    if (NOT _player_sdl_target_type STREQUAL "SHARED_LIBRARY")
        set(_player_sdl_runtime_target "")
    endif ()
endif ()

if (_player_sdl_runtime_target)
    if (APPLE)
        # Resolve package-manager symlinks before staging the SDL dylib. The
        # include/exclude pair keeps the dependency set limited to SDL itself.
        list(APPEND _player_runtime_dependency_args
                RUNTIME_DEPENDENCIES
                POST_INCLUDE_FILES "$<TARGET_FILE:${_player_sdl_runtime_target}>"
                POST_EXCLUDE_REGEXES ".*"
        )
    else ()
        get_target_property(_player_sdl_runtime_imported ${_player_sdl_runtime_target} IMPORTED)
        if (_player_sdl_runtime_imported)
            install(IMPORTED_RUNTIME_ARTIFACTS ${_player_sdl_runtime_target}
                    RUNTIME DESTINATION Bin COMPONENT Runtime
                    LIBRARY DESTINATION Bin COMPONENT Runtime
            )
        else ()
            install(TARGETS ${_player_sdl_runtime_target}
                    RUNTIME DESTINATION Bin COMPONENT Runtime
                    LIBRARY DESTINATION Bin COMPONENT Runtime
            )
        endif ()
    endif ()
endif ()

if (WIN32 AND MSVC)
    target_sources(${PLAYER_NAME} PRIVATE Player.manifest)
endif ()

install(TARGETS ${PLAYER_NAME}
        ${_player_runtime_dependency_args}
        RUNTIME DESTINATION Bin COMPONENT Runtime
        LIBRARY DESTINATION Bin COMPONENT Runtime
        FRAMEWORK DESTINATION Bin COMPONENT Runtime
)

configure_file("${CMAKE_CURRENT_SOURCE_DIR}/Player.ini.in"
        "${CMAKE_CURRENT_BINARY_DIR}/Player.ini" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/Player.ini"
        DESTINATION Bin
        COMPONENT Runtime
)

# Ballance Installer copies the original game's data to where the player reads
# it. It ships in Bin next to the player; on macOS it becomes an app of its own
# next to Ballance.app.
add_executable(BallanceInstaller Installer.cpp GameData.cpp GameData.h Utf8Path.h)
target_compile_features(BallanceInstaller PRIVATE cxx_std_17)
target_compile_definitions(BallanceInstaller PRIVATE SDL_MAIN_HANDLED)
target_link_libraries(BallanceInstaller PRIVATE SDL3::SDL3)
target_include_directories(BallanceInstaller PRIVATE "$<TARGET_PROPERTY:${_player_vxmath_dep},INTERFACE_INCLUDE_DIRECTORIES>")
# Bin/Installer next to Bin/Player.
set_target_properties(BallanceInstaller PROPERTIES OUTPUT_NAME Installer)
if (WIN32)
    set(_installer_resource_file "${CMAKE_CURRENT_SOURCE_DIR}/Installer.rc")
    set_source_files_properties("${_installer_resource_file}" PROPERTIES
            COMPILE_DEFINITIONS "INSTALLER_ICON_PATH=\"${PLAYER_SOURCE_DIR}/Player.ico\"")
    target_sources(BallanceInstaller PRIVATE "${_installer_resource_file}")
    target_link_libraries(BallanceInstaller PRIVATE shell32)
    set_target_properties(BallanceInstaller PROPERTIES WIN32_EXECUTABLE TRUE)
    if (MSVC)
        target_sources(BallanceInstaller PRIVATE Player.manifest)
        target_link_options(BallanceInstaller PRIVATE "/ENTRY:mainCRTStartup")
    endif ()
endif ()
install(TARGETS BallanceInstaller
        RUNTIME DESTINATION Bin COMPONENT Runtime
)
