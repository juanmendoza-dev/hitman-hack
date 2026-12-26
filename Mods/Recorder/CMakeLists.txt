cmake_minimum_required(VERSION 3.12)

file(GLOB_RECURSE SRC_FILES
        CONFIGURE_DEPENDS
        Src/*.cpp
        Src/*.h
)

# The bone reader is AimAssist's own file, so both mods read the same bones.
add_library(Recorder SHARED
        ${SRC_FILES}
        ${CMAKE_CURRENT_SOURCE_DIR}/../AimAssist/Src/BoneRead.cpp
)

target_include_directories(Recorder PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Src
        ${CMAKE_CURRENT_SOURCE_DIR}/../AimAssist/Src
)

target_link_libraries(Recorder PRIVATE
        ZHMModSDK
)
