cmake_minimum_required(VERSION 3.23)

project(RTSPAnalyzer VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Set Qt path for MSVC 2022
set(CMAKE_PREFIX_PATH "E:/QT/6.11.0/msvc2022_64")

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
    ${CMAKE_CURRENT_SOURCE_DIR}/src/probe/TSharkInterfaceResolver.cpp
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
)

add_executable(RTSPProbe ${PROBE_SOURCES})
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
            COMMAND "${_qt_windeployqt}" --no-translations --no-system-d3d-compiler "$<TARGET_FILE:RTSPProbe>"
            WORKING_DIRECTORY "$<TARGET_FILE_DIR:RTSPProbe>"
            COMMENT "Deploying Qt runtime (windeployqt) for RTSPProbe"
        )
    else()
        message(WARNING "windeployqt not found at: ${_qt_windeployqt}. RTSPProbe.exe may fail to run due to missing Qt DLLs.")
    endif()

    # --- Deploy FFmpeg DLLs ---
    add_custom_command(TARGET RTSPProbe POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg/bin/avcodec-62.dll"
        "${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg/bin/avformat-62.dll"
        "${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg/bin/avutil-60.dll"
        "${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg/bin/swresample-6.dll"
        "${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg/bin/swscale-9.dll"
        "$<TARGET_FILE_DIR:RTSPProbe>"
        COMMENT "Copying FFmpeg DLLs to output directory"
    )
endif()
