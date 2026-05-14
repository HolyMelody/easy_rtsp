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

find_package(Qt6 6.11.0 REQUIRED COMPONENTS Widgets Concurrent Network PrintSupport WebEngineWidgets)

# Core library sources
set(RTSP_ANALYZER_CORE_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/RTSPAnalyzerThread.cpp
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
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/ExpertTableModel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/ModernMessageDialog.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/SequenceDiagramWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/GopBarWidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/JitterWaterLevelWidget.cpp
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
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/PacketDetailPresenter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/qt/UiTheme.cpp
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

if(WIN32)
    target_link_libraries(rtsp_analyzer_core PRIVATE iphlpapi ws2_32)
endif()

# Link FFmpeg libraries to core library
target_link_directories(rtsp_analyzer_core PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg/lib
)

target_link_libraries(rtsp_analyzer_core PRIVATE
    avcodec
    avformat
    avutil
    swscale
    swresample
)

# Link Qt6::Widgets to core library
target_link_libraries(rtsp_analyzer_core PRIVATE Qt6::Widgets Qt6::Network Qt6::PrintSupport)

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

target_link_libraries(RTSPAnalyzer PRIVATE
    Qt6::Widgets
    Qt6::Concurrent
    Qt6::Core
    Qt6::Network
    Qt6::PrintSupport
    rtsp_analyzer_core
)

if(Qt6WebEngineWidgets_FOUND)
    target_link_libraries(RTSPAnalyzer PRIVATE Qt6::WebEngineWidgets)
endif()

# FFmpeg libraries for main executable
target_include_directories(RTSPAnalyzer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg/include
)

target_link_directories(RTSPAnalyzer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg/lib
)

target_link_libraries(RTSPAnalyzer PRIVATE
    avcodec
    avformat
    avutil
    swscale
    swresample
)

# Copy FFmpeg DLLs to output directory
if(WIN32)
    add_custom_command(TARGET RTSPAnalyzer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg/bin/avcodec-62.dll"
        $<TARGET_FILE_DIR:RTSPAnalyzer>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg/bin/avformat-62.dll"
        $<TARGET_FILE_DIR:RTSPAnalyzer>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg/bin/avutil-60.dll"
        $<TARGET_FILE_DIR:RTSPAnalyzer>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg/bin/swscale-9.dll"
        $<TARGET_FILE_DIR:RTSPAnalyzer>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg/bin/swresample-6.dll"
        $<TARGET_FILE_DIR:RTSPAnalyzer>
        COMMENT "Copying FFmpeg DLLs to output directory"
    )

    # Deploy Qt runtime DLLs so the executable can run from Explorer/terminal
    set(_qt_windeployqt "${CMAKE_PREFIX_PATH}/bin/windeployqt.exe")
    if(EXISTS "${_qt_windeployqt}")
        add_custom_command(TARGET RTSPAnalyzer POST_BUILD
            COMMAND "${_qt_windeployqt}" --no-translations --no-system-d3d-compiler "$<TARGET_FILE:RTSPAnalyzer>"
            COMMENT "Deploying Qt runtime (windeployqt) for RTSPAnalyzer"
        )
    endif()
endif()
