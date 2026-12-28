cmake_minimum_required(VERSION 3.12)

file(GLOB_RECURSE SRC_FILES
        CONFIGURE_DEPENDS
        Src/*.cpp
        Src/*.h
)

# The bone reader is AimAssist's and the ray is the recorder's, so all three mods use the same code for them.
add_library(GlowProbe SHARED
        ${SRC_FILES}
        ${CMAKE_CURRENT_SOURCE_DIR}/../AimAssist/Src/BoneRead.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/../Recorder/Src/RayCaster.cpp
)

target_include_directories(GlowProbe PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Src
        ${CMAKE_CURRENT_SOURCE_DIR}/../AimAssist/Src
        ${CMAKE_CURRENT_SOURCE_DIR}/../Recorder/Src
)

target_link_libraries(GlowProbe PRIVATE
        ZHMModSDK
)
