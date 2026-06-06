cmake_minimum_required(VERSION 3.23)

project(RTSPAnalyzer VERSION 1.0.0 LANGUAGES CXX)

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

find_package(Qt6 6.11.0 REQUIRED COMPONENTS Widgets Concurrent Network PrintSupport WebEngineWidgets Multimedia)

# Core library sources
set(RTSP_ANALYZER_CORE_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/RTSPAnalyzerThread.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/AnalysisSessionStore.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/RTSPHeaderParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/SDPParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/SDPTranslator.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/RTPParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/RTCPParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/JitterCalculator.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/ComplianceScorer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/TransportHealthScorer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/ReportExporterJson.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/ReportExporterMd.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/NALUParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/PacketIndexManager.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/AudioVideoSyncAnalyzer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/logging/Logger.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/logging/FileLogger.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/network/HttpClient.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/network/ConnectionMonitor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/network/SocketManager.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/network/TSharkProcess.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/network/TSharkParserWorker.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/network/ProbeClient.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/settings/AiProviderSettingsStore.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/resource/MemoryMonitor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/resource/CPUMonitor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/infrastructure/resource/HandleMonitor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/utility/string/StringUtil.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/utility/time/TimeUtil.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/utility/time/TimeUtils.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/application/controllers/RTSPPlayerController.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_Data.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_Runtime.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/VideoRenderWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/NativeFlowWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/ProtocolPieWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/DiagnosticTimelineWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RtpStreamInventoryWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/ExpertTableModel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/ModernMessageDialog.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/SequenceDiagramWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/GopBarWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/JitterWaterLevelWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/AudioAnalysisWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/AudioWaveformWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/AudioVideoSyncChartWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/qcustomplot/qcustomplot.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/GopUpdater.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/QoSUpdater.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/ScoresUpdater.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/AssessmentReportBuilder.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/StandardsComplianceMatrix.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/TabVisibilityUpdater.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/SDPTranslationHelper.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/ReportExporter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_UI.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_UI_SetupDeep.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_UI_SetupDashboard.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_UI_SetupSDPTranslation.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_UI_SetupSequenceDiagram.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_Events.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_Connections.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_Probe.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_Assessment.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_Export.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/RTSPAnalysisPage_Session.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/AiAnalysisOrchestrator.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/AiEvidenceProvider.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/AiChatModel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/AiChatDelegate.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/AiAnalysisPalette.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/AiToolCardWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/LocalAiChatServer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/ThemeManager.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/PacketDetailPresenter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/UiTheme.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/MicaHelper.cpp
)

add_library(rtsp_analyzer_core STATIC ${RTSP_ANALYZER_CORE_SOURCES})

if(MSVC)
    target_compile_options(rtsp_analyzer_core PRIVATE /FS)
endif()

target_include_directories(rtsp_analyzer_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/qcustomplot
)

set(FFMPEG_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg")
set(FFMPEG_INCLUDE_DIR "${FFMPEG_ROOT}/include")
set(FFMPEG_LIBRARY_DIR "${FFMPEG_ROOT}/lib")
set(FFMPEG_IMPORT_LIBRARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/ffmpeg-import-libs")
set(FFMPEG_LIBRARIES avcodec avformat avutil swscale swresample)

if(MSVC)
    set(_ffmpeg_import_libraries)
    set(_ffmpeg_defs
        avcodec avcodec-62.def
        avformat avformat-62.def
        avutil avutil-60.def
        swscale swscale-9.def
        swresample swresample-6.def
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
        add_custom_target(rtsp_analyzer_ffmpeg_import_libs DEPENDS ${_ffmpeg_import_libraries})
    endif()
    set(FFMPEG_LIBRARIES ${_ffmpeg_import_libraries})
endif()

if(TARGET rtsp_analyzer_ffmpeg_import_libs)
    add_dependencies(rtsp_analyzer_core rtsp_analyzer_ffmpeg_import_libs)
endif()

if(WIN32)
    target_link_libraries(rtsp_analyzer_core PRIVATE iphlpapi ws2_32 dwmapi)
endif()

# Link FFmpeg libraries to core library
target_link_directories(rtsp_analyzer_core PRIVATE
    ${FFMPEG_LIBRARY_DIR}
)

target_link_libraries(rtsp_analyzer_core PRIVATE
    ${FFMPEG_LIBRARIES}
)

# Link Qt6::Widgets to core library
target_link_libraries(rtsp_analyzer_core PRIVATE Qt6::Widgets Qt6::Concurrent Qt6::Network Qt6::PrintSupport)
target_link_libraries(rtsp_analyzer_core PRIVATE Qt6::Multimedia)

# Add WebEngine support if available
if(Qt6WebEngineWidgets_FOUND)
    target_compile_definitions(rtsp_analyzer_core PRIVATE QT_WEBENGINE_AVAILABLE)
    target_link_libraries(rtsp_analyzer_core PRIVATE Qt6::WebEngineWidgets)
endif()

# Main executable
add_executable(RTSPAnalyzer
    src/main.cpp
    resources/app_icon.qrc
)

set_target_properties(RTSPAnalyzer PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>"
)

target_link_libraries(RTSPAnalyzer PRIVATE
    Qt6::Widgets
    Qt6::Concurrent
    Qt6::Core
    Qt6::Network
    Qt6::PrintSupport
    Qt6::Multimedia
    rtsp_analyzer_core
)

if(Qt6WebEngineWidgets_FOUND)
    target_link_libraries(RTSPAnalyzer PRIVATE Qt6::WebEngineWidgets)
endif()

# FFmpeg libraries for main executable
target_include_directories(RTSPAnalyzer PRIVATE
    ${FFMPEG_INCLUDE_DIR}
)

target_link_directories(RTSPAnalyzer PRIVATE
    ${FFMPEG_LIBRARY_DIR}
)

target_link_libraries(RTSPAnalyzer PRIVATE
    ${FFMPEG_LIBRARIES}
)

if(TARGET rtsp_analyzer_ffmpeg_import_libs)
    add_dependencies(RTSPAnalyzer rtsp_analyzer_ffmpeg_import_libs)
endif()

# Copy FFmpeg DLLs to output directory
if(WIN32)
    set(_ffmpeg_dlls
        avcodec-62.dll
        avformat-62.dll
        avutil-60.dll
        swscale-9.dll
        swresample-6.dll
    )
    foreach(_ffmpeg_dll IN LISTS _ffmpeg_dlls)
        set(_ffmpeg_dll_path "${FFMPEG_ROOT}/bin/${_ffmpeg_dll}")
        if(EXISTS "${_ffmpeg_dll_path}")
            add_custom_command(TARGET RTSPAnalyzer POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_ffmpeg_dll_path}"
                $<TARGET_FILE_DIR:RTSPAnalyzer>
                COMMENT "Copying ${_ffmpeg_dll} to output directory"
            )
        else()
            message(WARNING "FFmpeg runtime DLL not found; RTSPAnalyzer may not start until it is installed: ${_ffmpeg_dll_path}")
        endif()
    endforeach()

    # Deploy Qt runtime DLLs so the executable can run from Explorer/terminal
    set(_qt_windeployqt "${CMAKE_PREFIX_PATH}/bin/windeployqt.exe")
    if(EXISTS "${_qt_windeployqt}")
        add_custom_command(TARGET RTSPAnalyzer POST_BUILD
            COMMAND "${_qt_windeployqt}" --no-translations --no-system-d3d-compiler --no-compiler-runtime "$<TARGET_FILE:RTSPAnalyzer>"
            COMMENT "Deploying Qt runtime (windeployqt) for RTSPAnalyzer"
        )
    endif()
endif()
