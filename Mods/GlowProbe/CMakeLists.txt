cmake_minimum_required(VERSION 3.12)

file(GLOB_RECURSE SRC_FILES
        CONFIGURE_DEPENDS
        Src/*.cpp
        Src/*.h
)

add_library(GlowProbe SHARED
        ${SRC_FILES}
)

target_include_directories(GlowProbe PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Src
)

target_link_libraries(GlowProbe PRIVATE
        ZHMModSDK
)
