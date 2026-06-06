cmake_minimum_required(VERSION 3.23)

project(RTSPProbe VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Set Qt path - supports both environment variable and hardcoded default
# Priority: QT_PATH env var > CMAKE_PREFIX_PATH env var > hardcoded default
if(DEFINED ENV{QT_PATH})
    set(CMAKE_PREFIX_PATH "$ENV{QT_PATH}")
    message(STATUS "Qt path from QT_PATH env var: $ENV{QT_PATH}")
elseif(DEFINED ENV{CMAKE_PREFIX_PATH})
    # Already set via environment
    message(STATUS "Qt path from CMAKE_PREFIX_PATH env var: $ENV{CMAKE_PREFIX_PATH}")
elseif(EXISTS "E:/QT/6.11.0/msvc2022_64")
    set(CMAKE_PREFIX_PATH "E:/QT/6.11.0/msvc2022_64")
    message(STATUS "Qt path from default location: E:/QT/6.11.0/msvc2022_64")
elseif(EXISTS "E:/Qt/6.11.0/msvc2022_64")
    set(CMAKE_PREFIX_PATH "E:/Qt/6.11.0/msvc2022_64")
    message(STATUS "Qt path from alternate location: E:/Qt/6.11.0/msvc2022_64")
else()
    message(FATAL_ERROR "Qt 6.11.0 not found. Please set QT_PATH environment variable or install Qt to E:/QT/6.11.0/msvc2022_64")
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(Qt6 6.11.0 REQUIRED COMPONENTS Widgets Concurrent Network PrintSupport)

# --- 1. Common Shared Resources ---
set(COMMON_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/logging/Logger.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/logging/FileLogger.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/utility/string/StringUtil.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/utility/time/TimeUtil.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/utility/time/TimeUtils.cpp
)

add_library(rtsp_common STATIC ${COMMON_SOURCES})
target_include_directories(rtsp_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(rtsp_common PUBLIC Qt6::Core)

# --- 2. Probe (Backend Analyzer) ---
set(PROBE_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/main_probe.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/ProbeControlCenter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/CaptureContext.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/HttpReportServer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/TSharkBatchDispatcher.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/TSharkCommandBuilder.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/TSharkProcessRunner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/TSharkJsonParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/TSharkProcess.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/TSharkParserWorker.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/PacketIndexer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/ProbeTcpServer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/engine/SDPParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/engine/RTPParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/engine/RTCPParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/engine/JitterCalculator.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/engine/NALUParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/AudioVideoSyncAnalyzer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/AudioStreamDecoder.cpp
)

add_executable(RTSPProbe ${PROBE_SOURCES})
set_target_properties(RTSPProbe PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>"
)
target_include_directories(RTSPProbe PRIVATE 
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg/include
)

target_link_directories(RTSPProbe PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg/lib
)

target_link_libraries(RTSPProbe PRIVATE 
    rtsp_common 
    Qt6::Core 
    Qt6::Network
    avcodec
    avformat
    avutil
)

if(WIN32)
    target_link_libraries(RTSPProbe PRIVATE iphlpapi ws2_32)
    
    # [IMPORTANT] Force Administrator Privileges via Linker Manifest
    # This is required for tshark/npcap to access network interfaces.
    set_target_properties(RTSPProbe PROPERTIES LINK_FLAGS "/MANIFESTUAC:\"level='requireAdministrator' uiAccess='false'\"")

    # Deploy Qt runtime DLLs so the executable can run from Explorer/terminal
    # without requiring manual PATH configuration.
    set(_qt_windeployqt "${CMAKE_PREFIX_PATH}/bin/windeployqt.exe")
    if(EXISTS "${_qt_windeployqt}")
        add_custom_command(TARGET RTSPProbe POST_BUILD
            COMMAND "${_qt_windeployqt}" --no-translations --no-system-d3d-compiler --no-compiler-runtime "$<TARGET_FILE:RTSPProbe>"
            WORKING_DIRECTORY "$<TARGET_FILE_DIR:RTSPProbe>"
            COMMENT "Deploying Qt runtime (windeployqt) for RTSPProbe"
        )
    else()
        message(WARNING "windeployqt not found at: ${_qt_windeployqt}. RTSPProbe.exe may fail to run due to missing Qt DLLs.")
    endif()

    set(_ffmpeg_defs
        avcodec avcodec-62.def
        avformat avformat-62.def
        avutil avutil-60.def
        swscale swscale-9.def
        swresample swresample-6.def
    )
    set(_ffmpeg_import_libraries)
    list(LENGTH _ffmpeg_defs _ffmpeg_defs_len)
    math(EXPR _ffmpeg_defs_last "${_ffmpeg_defs_len} - 1")
    foreach(_idx RANGE 0 ${_ffmpeg_defs_last} 2)
        math(EXPR _def_idx "${_idx} + 1")
        list(GET _ffmpeg_defs ${_idx} _lib_name)
        list(GET _ffmpeg_defs ${_def_idx} _def_name)
        set(_def_path "${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg/lib/${_def_name}")
        set(_import_lib "${CMAKE_CURRENT_BINARY_DIR}/ffmpeg-import-libs/${_lib_name}.lib")
        if(EXISTS "${_def_path}")
            add_custom_command(
                OUTPUT "${_import_lib}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/ffmpeg-import-libs"
                COMMAND "${CMAKE_AR}" /machine:${CMAKE_VS_PLATFORM_NAME} /def:${_def_path} /out:${_import_lib}
                DEPENDS "${_def_path}"
                VERBATIM
                COMMENT "Generating ${_lib_name}.lib from ${_def_name}"
            )
            list(APPEND _ffmpeg_import_libraries "${_import_lib}")
        else()
            message(WARNING "FFmpeg import definition not found: ${_def_path}")
            list(APPEND _ffmpeg_import_libraries "${_lib_name}")
        endif()
    endforeach()
    if(_ffmpeg_import_libraries)
        add_custom_target(rtsp_probe_ffmpeg_import_libs DEPENDS ${_ffmpeg_import_libraries})
        add_dependencies(RTSPProbe rtsp_probe_ffmpeg_import_libs)
        target_link_directories(RTSPProbe PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/ffmpeg-import-libs")
        target_link_libraries(RTSPProbe PRIVATE ${_ffmpeg_import_libraries})
    endif()

    # --- Deploy FFmpeg DLLs ---
    set(_ffmpeg_dlls
        avcodec-62.dll
        avformat-62.dll
        avutil-60.dll
        swresample-6.dll
        swscale-9.dll
    )
    foreach(_ffmpeg_dll IN LISTS _ffmpeg_dlls)
        set(_ffmpeg_dll_path "${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg/bin/${_ffmpeg_dll}")
        if(EXISTS "${_ffmpeg_dll_path}")
            add_custom_command(TARGET RTSPProbe POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_ffmpeg_dll_path}"
                $<TARGET_FILE_DIR:RTSPProbe>
                COMMENT "Copying ${_ffmpeg_dll} to output directory"
            )
        else()
            message(WARNING "FFmpeg runtime DLL not found; RTSPProbe may require manual deployment: ${_ffmpeg_dll_path}")
        endif()
    endforeach()
endif()
