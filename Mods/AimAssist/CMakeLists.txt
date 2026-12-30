cmake_minimum_required(VERSION 3.12)

file(GLOB_RECURSE SRC_FILES
        CONFIGURE_DEPENDS
        Src/*.cpp
        Src/*.c
        Src/*.hpp
        Src/*.h
)

# The ray is the recorder's own file, so both mods ask the game the same way.
add_library(AimAssist SHARED
        ${SRC_FILES}
        ${CMAKE_CURRENT_SOURCE_DIR}/../Recorder/Src/RayCaster.cpp
)

target_include_directories(AimAssist PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Src
        ${CMAKE_CURRENT_SOURCE_DIR}/../Recorder/Src
)

target_link_libraries(AimAssist PRIVATE
        ZHMModSDK
)

target_compile_options(AimAssist PRIVATE /Ob2 /GL)
target_link_options(AimAssist PRIVATE /LTCG /INCREMENTAL:NO /OPT:REF /OPT:ICF)
