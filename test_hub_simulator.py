import socket
import struct
import time

# RTSP-Analyzer Frame Header
# struct FrameHeader {
#     uint32_t magic;      // 0x52545350
#     uint32_t length;     // Total frame length
#     uint32_t type;       // MessageType
# };

MAGIC_NUM = 0x52545350
TYPE_START_CAPTURE = 1
TYPE_GET_DETAIL = 3

def send_frame(s, msg_type, payload):
    header = struct.pack('<III', MAGIC_NUM, 12 + len(payload), msg_type)
    s.sendall(header + payload)

def main():
    server_addr = ('127.0.0.1', 9999)
    print(f"Connecting to Probe Server at {server_addr}...")
    
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            s.connect(server_addr)
            print("Connected!")
            
            # 1. Send START_CAPTURE
            url = "rtsp://127.0.0.1:554/live"
            print(f"Sending START_CAPTURE for {url}...")
            send_frame(s, TYPE_START_CAPTURE, url.encode('utf-8'))
            
            # 2. Keep alive and listen for summaries
            print("Listening for updates (10 seconds)...")
            start_time = time.time()
            while time.time() - start_time < 10:
                header_data = s.recv(12)
                if not header_data: break
                
                magic, length, mtype = struct.unpack('<III', header_data)
                payload_len = length - 12
                payload = s.recv(payload_len) if payload_len > 0 else b""
                
                if mtype == 100: # PROBE_SUMMARY
                    # struct ProbeSummary { double pps, bps, jitter, loss_rate; uint32_t rtt; }
                    pps, bps, jitter, loss = struct.unpack('<dddd', payload[:32])
                    print(f"[SUMMARY] PPS: {pps:.0f}, BPS: {bps/1000:.0f} kbps, Jitter: {jitter:.1f}ms, Loss: {loss:.2f}%")
                elif mtype == 101: # PACKET_INDEX
                    print(f"[PACKET] Received index update")
                
            # 3. Test GET_DETAIL
            print("Testing GET_DETAIL for Frame #1...")
            send_frame(s, TYPE_GET_DETAIL, struct.pack('<I', 1))
            
            # Wait for detail response
            header_data = s.recv(12)
            if header_data:
                magic, length, mtype = struct.unpack('<III', header_data)
                if mtype == 102: # PACKET_DETAIL
                    detail = s.recv(length - 12).decode('utf-8', errors='ignore')
                    print(f"[DETAIL] Received {len(detail)} bytes of detail data")
                    
    except Exception as e:
        print(f"Error: {e}")

if __name__ == "__main__":
    main()
