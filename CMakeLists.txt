cmake_minimum_required(VERSION 3.23)

project(EasyPlayerRTSPWin VERSION 1.0.0 LANGUAGES CXX)

# One workspace, two executables:
# - RTSPAnalyzer: frontend / Hub
# - RTSPProbe: backend / Probe
#
# Keep all runtime outputs under the root build tree so the frontend can resolve
# the backend binary without guessing historical folder names.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

add_subdirectory(RTSPAnalyzer)
add_subdirectory(RTSPProbe)

foreach(_target IN ITEMS RTSPAnalyzer RTSPProbe)
    if(TARGET ${_target})
        set_target_properties(${_target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>"
        )
    endif()
endforeach()
