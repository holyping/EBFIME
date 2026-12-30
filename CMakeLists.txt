cmake_minimum_required(VERSION 3.20)
project(EBFIME LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8 /W3 /permissive- /EHsc)
    add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
endif()

# Core library: binary .mb format, mmap dictionary, input state machine
add_library(ebf_core STATIC
    src/common/mb_format.h
    src/common/mb_dict.h
    src/common/mb_dict.cpp
    src/common/input_engine.h
    src/common/input_engine.cpp
    src/common/settings.h
    src/common/settings.cpp
)
target_include_directories(ebf_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
if(WIN32)
    target_link_libraries(ebf_core PUBLIC kernel32 advapi32)
endif()

# Code table converter and .mb builder
add_executable(ebf_mb_maker
    src/mb_maker/main.cpp
)
target_link_libraries(ebf_mb_maker PRIVATE ebf_core)

# Unit tests & performance benchmark
add_executable(ebf_tests
    src/tests/test_main.cpp
)
target_link_libraries(ebf_tests PRIVATE ebf_core)
if(WIN32)
    target_link_libraries(ebf_tests PRIVATE ole32 oleaut32 user32 uuid)
endif()

# Windows 11 TSF IME DLL
if(WIN32)
    add_library(ebfime SHARED
        src/ime/globals.h
        src/ime/globals.cpp
        src/ime/register.h
        src/ime/register.cpp
        src/ime/candidate_ui.h
        src/ime/candidate_ui.cpp
        src/ime/config_ui.h
        src/ime/config_ui.cpp
        src/ime/display_attr.h
        src/ime/display_attr.cpp
        src/ime/edit_session.h
        src/ime/edit_session.cpp
        src/ime/langbar.h
        src/ime/langbar.cpp
        src/ime/text_service.h
        src/ime/text_service.cpp
        src/ime/dllmain.cpp
        src/ime/ebfime.def
        src/ime/resource.h
        src/ime/ime.rc
    )
    target_link_libraries(ebfime PRIVATE
        ebf_core
        ole32
        oleaut32
        advapi32
        user32
        gdi32
        uuid
        shlwapi
    )
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set_target_properties(ebfime PROPERTIES OUTPUT_NAME "EBFIME64")
    else()
        set_target_properties(ebfime PROPERTIES OUTPUT_NAME "EBFIME32")
    endif()
    set_target_properties(ebfime PROPERTIES PREFIX "")

    option(EBF_BUILD_SETUP "Build standalone EBFIME_Setup.exe installer" OFF)
    if(EBF_BUILD_SETUP AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        add_executable(ebf_setup WIN32
            src/setup/main.cpp
            src/setup/resource.h
            src/setup/setup.rc
        )
        add_dependencies(ebf_setup ebfime)
        target_include_directories(ebf_setup PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(ebf_setup PRIVATE
            ole32
            shell32
            comctl32
            advapi32
            user32
            gdi32
            uuid
        )
        set_target_properties(ebf_setup PROPERTIES OUTPUT_NAME "EBFIME_Setup")
        if(MSVC)
            target_link_options(ebf_setup PRIVATE "/MANIFESTUAC:level='requireAdministrator' uiAccess='false'")
        endif()
        add_custom_command(TARGET ebf_setup POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE:ebf_setup>"
                "${CMAKE_CURRENT_SOURCE_DIR}/超强两笔输入法安装程序.exe"
            COMMENT "Copying 超强两笔输入法安装程序.exe to repository root"
        )
    endif()
endif()
