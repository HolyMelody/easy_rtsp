
import socket
import struct
import time

# Configuration
PROBE_IP = "127.0.0.1"
CMD_PORT = 9999
MAGIC = 0x52545350
RTSP_URL = "rtsp://192.168.2.107:554/main"

def start_capture_and_keep_alive():
    try:
        # 1. 连接命令端口
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.connect((PROBE_IP, CMD_PORT))
        print(f"[HUB SIMULATOR] Connected to {PROBE_IP}:{CMD_PORT}")

        # 2. 发送 START_CAPTURE
        payload = RTSP_URL.encode()
        header = struct.pack("<III", MAGIC, 12 + len(payload), 1) # Type 1 = START_CAPTURE
        s.sendall(header + payload)
        print(f"[HUB SIMULATOR] Sent START_CAPTURE: {RTSP_URL}")

        # 3. 持续发送心跳，保持连接不被断开
        print("[HUB SIMULATOR] Entering Heartbeat Loop (Press Ctrl+C to stop)...")
        while True:
            # Type 0 = HEARTBEAT
            hb_header = struct.pack("<III", MAGIC, 12, 0)
            s.sendall(hb_header)
            time.sleep(3) # 每3秒发一次心跳 (后端超时是15秒)
    except Exception as e:
        print(f"[HUB SIMULATOR] Error: {e}")
    finally:
        s.close()

if __name__ == "__main__":
    start_capture_and_keep_alive()
