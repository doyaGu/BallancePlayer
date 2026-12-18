include(FetchContent)
set(_local_googletest "${PROJECT_SOURCE_DIR}/build/_deps/googletest-src")
if (EXISTS "${_local_googletest}/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_GOOGLETEST "${_local_googletest}" CACHE PATH "" FORCE)
endif ()
FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.18.0
)

# For Windows: Prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_custom_target(player_ci_tests)

function(add_player_test test_name)
    cmake_parse_arguments(TEST "" "" "SOURCES;DEPENDENCIES" ${ARGN})

    add_executable(${test_name} ${TEST_SOURCES})
    add_dependencies(player_ci_tests ${test_name})
    target_compile_features(${test_name} PUBLIC cxx_std_17)

    target_include_directories(${test_name} PRIVATE
            "${PROJECT_BINARY_DIR}/src/generated"
            "${PLAYER_INCLUDE_DIR}"
            "${PLAYER_SOURCE_DIR}"
    )

    target_link_libraries(${test_name} PRIVATE
            gtest_main
            gmock
            ${TEST_DEPENDENCIES}
    )

    target_compile_definitions(${test_name} PRIVATE "PLAYER_TEST")

    set_target_properties(${test_name} PROPERTIES FOLDER "Tests")

    if (WIN32)
        # Parallel post-build steps copy runtime DLLs next to each executable.
        set_target_properties(${test_name} PROPERTIES
                RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${test_name}")
    endif ()
    if (COMMAND ckre_copy_runtime_dependencies)
        ckre_copy_runtime_dependencies(${test_name})
    endif ()
    add_test(NAME ${test_name} COMMAND ${test_name})
endfunction()

add_player_test(GameConfigTest
        SOURCES GameConfigTest.cpp
        ${PLAYER_SOURCE_DIR}/GameConfig.cpp
        ${PLAYER_SOURCE_DIR}/IniFile.cpp
        ${PLAYER_SOURCE_DIR}/Utils.cpp
        DEPENDENCIES VxMath
)

add_player_test(PlayerOptionsTest
        SOURCES PlayerOptionsTest.cpp
        ${PLAYER_SOURCE_DIR}/PlayerOptions.cpp
        ${PLAYER_SOURCE_DIR}/CmdlineParser.cpp
        ${PLAYER_SOURCE_DIR}/GameConfig.cpp
        ${PLAYER_SOURCE_DIR}/IniFile.cpp
        ${PLAYER_SOURCE_DIR}/Utils.cpp
        DEPENDENCIES VxMath
)

add_player_test(GameDataTest
        SOURCES GameDataTest.cpp
        ${PLAYER_SOURCE_DIR}/GameData.cpp
        ${PLAYER_SOURCE_DIR}/UserLayout.cpp
        ${PLAYER_SOURCE_DIR}/GameConfig.cpp
        ${PLAYER_SOURCE_DIR}/IniFile.cpp
        ${PLAYER_SOURCE_DIR}/Utils.cpp
        DEPENDENCIES VxMath
)

add_player_test(CmdlineParserTest
        SOURCES CmdlineParserTest.cpp
        ${PLAYER_SOURCE_DIR}/CmdlineParser.cpp
        DEPENDENCIES VxMath
)

if (WIN32 AND MSVC)
    target_sources(GameConfigTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../src/Player.manifest")
endif ()
