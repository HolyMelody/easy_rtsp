import os
import codecs

def convert_to_utf8_bom(file_path):
    try:
        with open(file_path, 'rb') as f:
            content = f.read()
        
        # Check if already has BOM
        if content.startswith(codecs.BOM_UTF8):
            print(f"Skipping (already UTF-8 BOM): {file_path}")
            return

        # Try decoding as UTF-8
        try:
            decoded_content = content.decode('utf-8')
        except UnicodeDecodeError:
            # If fail, try GBK (common on Chinese Windows)
            try:
                decoded_content = content.decode('gbk')
            except UnicodeDecodeError:
                print(f"Error: Could not decode {file_path}")
                return

        # Write back with BOM
        with open(file_path, 'wb') as f:
            f.write(codecs.BOM_UTF8)
            f.write(decoded_content.encode('utf-8'))
        print(f"Converted: {file_path}")
    except Exception as e:
        print(f"Error processing {file_path}: {e}")

def main():
    root_dir = r'D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\RTSP-Analyzer\src'
    extensions = ('.h', '.cpp', '.hpp', '.c')
    
    for root, dirs, files in os.walk(root_dir):
        for file in files:
            if file.endswith(extensions):
                full_path = os.path.join(root, file)
                convert_to_utf8_bom(full_path)

if __name__ == "__main__":
    main()
