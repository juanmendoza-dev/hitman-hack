cmake_minimum_required(VERSION 3.12)

file(GLOB_RECURSE SRC_FILES
        CONFIGURE_DEPENDS
        Src/*.cpp
        Src/*.c
        Src/*.hpp
        Src/*.h
)

add_library(AimAssist SHARED
        ${SRC_FILES}
)

target_include_directories(AimAssist PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Src
)

target_link_libraries(AimAssist PRIVATE
        ZHMModSDK
)

target_compile_options(AimAssist PRIVATE /Ob2 /GL)
target_link_options(AimAssist PRIVATE /LTCG /INCREMENTAL:NO /OPT:REF /OPT:ICF)
