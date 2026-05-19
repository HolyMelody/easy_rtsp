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

set(FFMPEG_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg")
set(FFMPEG_INCLUDE_DIR "${FFMPEG_ROOT}/include")
set(FFMPEG_LIBRARY_DIR "${FFMPEG_ROOT}/lib")
set(FFMPEG_IMPORT_LIBRARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/ffmpeg-import-libs")
set(FFMPEG_LIBRARIES avcodec avformat avutil swresample swscale)

if(MSVC)
    set(_ffmpeg_import_libraries)
    set(_ffmpeg_defs
        avcodec avcodec-62.def
        avformat avformat-62.def
        avutil avutil-60.def
        swresample swresample-6.def
        swscale swscale-9.def
    )
    list(LENGTH _ffmpeg_defs _ffmpeg_defs_len)
    math(EXPR _ffmpeg_defs_last "${_ffmpeg_defs_len} - 1")
    foreach(_idx RANGE 0 ${_ffmpeg_defs_last} 2)
        math(EXPR _def_idx "${_idx} + 1")
        list(GET _ffmpeg_defs ${_idx} _lib_name)
        list(GET _ffmpeg_defs ${_def_idx} _def_name)
        set(_def_path "${FFMPEG_LIBRARY_DIR}/${_def_name}")
        set(_import_lib "${FFMPEG_IMPORT_LIBRARY_DIR}/${_lib_name}.lib")
        if(EXISTS "${_def_path}")
            add_custom_command(
                OUTPUT "${_import_lib}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${FFMPEG_IMPORT_LIBRARY_DIR}"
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
        add_custom_target(ffmpeg_import_libs DEPENDS ${_ffmpeg_import_libraries})
    endif()
    set(FFMPEG_LIBRARIES ${_ffmpeg_import_libraries})
endif()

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
    ${FFMPEG_INCLUDE_DIR}
)

target_link_directories(RTSPProbe PRIVATE
    ${FFMPEG_LIBRARY_DIR}
)

target_link_libraries(RTSPProbe PRIVATE 
    rtsp_common 
    Qt6::Core 
    Qt6::Network
    ${FFMPEG_LIBRARIES}
)

if(TARGET ffmpeg_import_libs)
    add_dependencies(RTSPProbe ffmpeg_import_libs)
endif()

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

endif()
