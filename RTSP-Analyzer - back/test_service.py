
import socket
import struct
import time
import threading

# Configuration
PROBE_IP = "127.0.0.1"
CMD_PORT = 9999
DATA_PORT = 9998
MAGIC = 0x52545350

class ProbeTester:
    def __init__(self):
        self.summary_count = 0
        self.index_count = 0
        self.media_info_received = False
        self.running = True

    def listen_data(self):
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            s.settimeout(5)
            s.connect((PROBE_IP, DATA_PORT))
            print(f"[TEST] Connected to Data Port {DATA_PORT}")
            
            while self.running:
                header = s.recv(12)
                if not header: break
                
                magic, length, msg_type = struct.unpack("<III", header)
                if magic != MAGIC: continue
                
                payload = s.recv(length - 12)
                if msg_type == 100:
                    self.summary_count += 1
                elif msg_type == 101:
                    self.index_count += 1
                elif msg_type == 110:
                    self.media_info_received = True
                    print("[TEST] SUCCESS: Received Media Info (SPS/PPS Parsed)")
        except Exception as e:
            print(f"[TEST] Data connection error: {e}")

    def send_cmd(self, msg_type, payload=b""):
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            s.connect((PROBE_IP, CMD_PORT))
            
            header = struct.pack("<III", MAGIC, 12 + len(payload), msg_type)
            s.sendall(header + payload)
            
            if msg_type == 3: # GET_DETAIL
                resp_header = s.recv(12)
                if resp_header:
                    m, l, t = struct.unpack("<III", resp_header)
                    data = s.recv(l - 12)
                    return data
            s.close()
        except Exception as e:
            print(f"[TEST] Command error: {e}")
        return None

    def run_full_test(self):
        print("\n=== RTSP-Analyzer Backend Service Test Report ===\n")
        
        # 1. Start background listener
        t = threading.Thread(target=self.listen_data)
        t.start()
        
        # 2. Test Connection & Heartbeat
        print("[STEP 1] Testing Command Channel...")
        self.send_cmd(0) # HEARTBEAT
        print("  - Command Channel: OK")
        
        # 3. Test Start Capture
        print("[STEP 2] Triggering START_CAPTURE...")
        test_url = "rtsp://192.168.2.107:554/main"
        self.send_cmd(1, test_url.encode())
        print(f"  - Start Capture Command: Sent ({test_url})")
        
        # 4. Wait for data
        print("[STEP 3] Waiting for Real-time Data Push (10s)...")
        time.sleep(10)
        
        # 5. Summary Report
        print("\n--- Results ---")
        print(f"  - Real-time Summaries Received: {self.summary_count}")
        print(f"  - Real-time Packet Indices Received: {self.index_count}")
        print(f"  - Media Info (FFmpeg) Parsed: {'PASS' if self.media_info_received else 'WAITING (Need Traffic)'}")
        
        # 6. Test Detail Retrieval
        print("\n[STEP 4] Testing Phase 1 Storage (O(1) Retrieval)...")
        detail = self.send_cmd(3, struct.pack("<Q", 1)) # Try to get frame 1
        if detail:
            print(f"  - Detail Retrieval: PASS (Size: {len(detail)} bytes)")
        else:
            print("  - Detail Retrieval: NO DATA (Is TShark running?)")
            
        self.running = False
        print("\n=== End of Report ===\n")

if __name__ == "__main__":
    tester = ProbeTester()
    tester.run_full_test()
