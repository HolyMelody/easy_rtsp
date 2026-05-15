--- FRONTEND LOG ---
[SYS] Probe already running on port 9999, connecting directly...
[DEBUG] Connecting to probe at 127.0.0.1:9999...
[INFO] Successfully connected to external probe.
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[CMD] Sent START_CAPTURE for rtsp://192.168.2.245:554/ch01 (Interface: AUTO)
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[CMD] Sent START_CAPTURE for rtsp://192.168.2.241:554/ch01 (Interface: AUTO)
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[ERROR] Socket error: The remote host closed the connection
[WARN] Disconnected from probe. Retrying...
[SYS] Probe already running on port 9999, connecting directly...
[DEBUG] Connecting to probe at 127.0.0.1:9999...
[INFO] Successfully connected to external probe.
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received
[DEBUG] Heartbeat ACK received

--- BACKEND LOG ---
[INFO] VideoRenderWidget::play() called with URL: rtsp://192.168.2.245:554/ch01
[INFO] Creating RTSPPlayerController...
[INFO] Initializing RTSPPlayerController...
[INFO] RTSPPlayerController::initialize() called
[INFO] Initializing FFmpeg network...
[INFO] FFmpeg network initialized successfully
[INFO] RTSPPlayerController initialized successfully
[INFO] RTSPPlayerController initialized successfully
[INFO] Stopping existing playback...
[INFO] Starting new playback...
[INFO] Playback started
[INFO] [RTSP] Starting playback for URL: rtsp://192.168.2.245:554/ch01
[INFO] [RTSP] Status updated to: Connecting...
[INFO] [RTSP] Trying auto transport...
[INFO] [RTSP] Opening stream with transport=auto
[INFO] [RTSP] Allocating format context...
[INFO] [RTSP] Calling avformat_open_input (with hard timeout)...
[INFO] [RTSP] avformat_open_input returned: -1414092869
[ERROR] [RTSP] avformat_open_input failed: Immediate exit requested
[ERROR] [RTSP] Auto transport open failed: Immediate exit requested, retrying with TCP...
[INFO] [RTSP] Trying TCP transport...
[INFO] [RTSP] Opening stream with transport=tcp
[INFO] [RTSP] Allocating format context...
[INFO] [RTSP] Calling avformat_open_input (with hard timeout)...
[INFO] [RTSP] avformat_open_input returned: -1414092869
[ERROR] [RTSP] avformat_open_input failed: Immediate exit requested
[ERROR] [RTSP] TCP open failed: Immediate exit requested, retrying with UDP...
[INFO] [RTSP] Trying UDP transport...
[INFO] [RTSP] Opening stream with transport=udp
[INFO] [RTSP] Allocating format context...
[INFO] [RTSP] Calling avformat_open_input (with hard timeout)...
[INFO] VideoRenderWidget::play() called with URL: rtsp://192.168.2.241:554/ch01
[INFO] Stopping existing playback...
[INFO] Starting new playback...
[INFO] Playback started
[INFO] [RTSP] avformat_open_input returned: -1414092869
[ERROR] [RTSP] avformat_open_input failed: Immediate exit requested
[ERROR] [RTSP] ERROR: Failed to open stream: Immediate exit requested
[INFO] [RTSP] Starting playback for URL: rtsp://192.168.2.241:554/ch01
[INFO] [RTSP] Status updated to: Connecting...
[INFO] [RTSP] Trying auto transport...
[INFO] [RTSP] Opening stream with transport=auto
[INFO] [RTSP] Allocating format context...
[INFO] [RTSP] Calling avformat_open_input (with hard timeout)...
[INFO] [RTSP] avformat_open_input returned: 0
[INFO] [RTSP] Stream opened successfully
[INFO] [RTSP] Calling avformat_find_stream_info...
[INFO] [RTSP] avformat_find_stream_info returned: 0
[INFO] [RTSP] Found 2 streams
[INFO] [RTSP] Finding video stream...
[INFO] [RTSP] Video stream found at index 0
[INFO] [RTSP] Finding decoder for codec_id=hevc (173)...
[INFO] [RTSP] Codec found: hevc
[INFO] [RTSP] Allocating codec context...
[INFO] [RTSP] codecpar extradata_size=80 width=2560 height=1440
[INFO] [RTSP] Opening codec...
[INFO] [RTSP] Codec opened successfully
[INFO] [RTSP] Stream resolution: 2560x1440