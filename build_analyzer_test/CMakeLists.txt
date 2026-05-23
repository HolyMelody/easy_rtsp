cmake_minimum_required(VERSION 3.23)
project(AudioVideoSyncAnalyzerTest CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_PREFIX_PATH "E:/QT/6.11.0/msvc2022_64")
find_package(Qt6 REQUIRED COMPONENTS Core)

# Library with the analyzer implementation
add_library(audio_video_sync_lib STATIC
    ../RTSPProbe/src/analysis/AudioVideoSyncAnalyzer.cpp
)

target_include_directories(audio_video_sync_lib PUBLIC 
    ../RTSPProbe/src
)

target_link_libraries(audio_video_sync_lib PUBLIC Qt6::Core)

# Optionally add an executable test
