#!/usr/bin/env python3
"""
ESP32-CAM FAST Barcode + OCR Detector (Optimized for blurry barcodes)

USAGE:
------
1. With ESP32 Hardware:
   python barcode_detector.py <ESP32CAM_IP> <ESP32_IP>
   Example: python barcode_detector.py 192.168.1.100 192.168.1.101

2. Test Mode (Laptop Camera):
   python barcode_detector.py test
   (Items detected will be shown in console instead of sending to ESP32)
"""

import requests
import cv2
import numpy as np
from pyzbar.pyzbar import decode
import time
from datetime import datetime
import re
from concurrent.futures import ThreadPoolExecutor
import queue

try:
    import pytesseract
    TESSERACT_AVAILABLE = True
except ImportError:
    TESSERACT_AVAILABLE = False
    print("Install OCR: pip install pytesseract Pillow")


class SmartBarcodeDetector:
    def __init__(self, esp32cam_ip=None, esp32_ip=None, test_mode=False):
        self.test_mode = test_mode
        self.esp32cam_ip = esp32cam_ip
        self.esp32_ip = esp32_ip
        
        if not test_mode:
            self.capture_url = f"http://{esp32cam_ip}/capture"
            self.control_url = f"http://{esp32_ip}/control"
        else:
            self.capture_url = None
            self.control_url = None

        # Product database
        self.product_map = {
            "8906038532990": ("Pepsi", 10.0),
            "9780201379624": ("Chips", 1.0),
            "5012345678900": ("Maggi", 1.0),
            "123456789012": ("Namkeen", 1.0),
            "789456123789": ("Chips", 1.0),
            "345678901234": ("Maggi", 1.0),
            "456789012345": ("Coke", 1.0),
            "567890123456": ("Lays", 1.0),
            "678901234567": ("KitKat", 1.0),
            "7890123456784": ("Bisc", 1.0),
            "890123456789": ("Juice", 1.0),
            "8901262175876": ("Chips", 1.0),
            "8904063257932": ("Bisc", 1.0),
        }

        self.recent_detections = {}
        self.cooldown = 2
        self.detection_count = 0
        self.ocr_count = 0
        self.fps = 0
        self.last_fps_time = time.time()
        self.frame_count = 0

        self.session = requests.Session()
        self.session.headers.update({'Connection': 'keep-alive'})

        self.ocr_executor = ThreadPoolExecutor(max_workers=1)
        self.ocr_result_queue = queue.Queue(maxsize=1)
        self.ocr_running = False

        self.ocr_frame_skip = 3
        self.ocr_frame_counter = 0

        self.number_patterns = [
            r'\b\d{12,13}\b',
            r'\b\d{8}\b',
            r'\b\d{10,14}\b',
        ]

    def gamma_correct(self, frame, gamma=1.5):
        lookUpTable = np.array([((i / 255.0) ** (1.0 / gamma)) * 255
                                for i in range(256)]).astype("uint8")
        return cv2.LUT(frame, lookUpTable)

    def is_recently_detected(self, barcode):
        current = time.time()
        if barcode in self.recent_detections:
            if current - self.recent_detections[barcode] < self.cooldown:
                return True
        self.recent_detections[barcode] = current
        return False

    def send_to_esp32(self, barcode, source="barcode"):
        if barcode in self.product_map:
            name, price = self.product_map[barcode]
            
            if self.test_mode:
                # Test mode: Just print to console
                print(f"🛒 [TEST MODE] Detected: {name} | Price: ₹{price} | Source: {source}")
                return True
            
            # ESP32 mode: Send to hardware
            try:
                url = f"{self.control_url}?name={requests.utils.quote(name)}&price={price}"
                response = self.session.get(url, timeout=2)
                if response.status_code == 200:
                    print(f"✅ Sent to ESP32: {name} ₹{price} ({source})")
                    return True
            except Exception as e:
                print(f"❌ Send error: {e}")
        return False

    def detect_barcode_fast(self, frame):
        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
        barcodes = decode(gray)
        if barcodes:
            return [(b.data.decode('utf-8'), b.type, b.rect, 'gray') for b in barcodes]
        clahe = cv2.createCLAHE(clipLimit=2.0, tileGridSize=(8,8))
        enhanced = clahe.apply(gray)
        barcodes = decode(enhanced)
        return [(b.data.decode('utf-8'), b.type, b.rect, 'enhanced') for b in barcodes]

    def preprocess_for_ocr(self, img):
        gray = cv2.cvtColor(img, cv2.COLOR_BGR2GRAY)
        gray = cv2.GaussianBlur(gray, (3, 3), 0)
        thresh = cv2.adaptiveThreshold(gray, 255, cv2.ADAPTIVE_THRESH_MEAN_C,
                                       cv2.THRESH_BINARY, 15, 8)
        kernel = np.ones((1, 1), np.uint8)
        cleaned = cv2.morphologyEx(thresh, cv2.MORPH_CLOSE, kernel)
        return cleaned

    def ocr_worker(self, frame_small):
        try:
            frame_small = self.gamma_correct(frame_small, gamma=1.4)
            processed = self.preprocess_for_ocr(frame_small)
            processed = cv2.resize(processed, None, fx=2.5, fy=2.5, interpolation=cv2.INTER_CUBIC)

            config = r'--oem 3 --psm 6 -c tessedit_char_whitelist=0123456789'
            text = pytesseract.image_to_string(processed, config=config)

            results = []
            for pattern in self.number_patterns:
                matches = re.findall(pattern, text)
                for match in matches:
                    if self.validate_number(match):
                        results.append(match)
            return list(set(results))
        except Exception:
            return []

    def start_ocr_async(self, frame_small):
        if not self.ocr_running:
            self.ocr_running = True
            future = self.ocr_executor.submit(self.ocr_worker, frame_small)
            future.add_done_callback(self.ocr_done_callback)

    def ocr_done_callback(self, future):
        try:
            result = future.result()
            if not self.ocr_result_queue.full():
                self.ocr_result_queue.put(result)
        finally:
            self.ocr_running = False

    def get_ocr_results(self):
        try:
            return self.ocr_result_queue.get_nowait()
        except queue.Empty:
            return None

    def validate_number(self, num_str):
        return 6 <= len(num_str) <= 14 and not num_str.startswith('0000')

    def calculate_similarity(self, s1, s2):
        if s1 == s2:
            return 100
        if abs(len(s1) - len(s2)) > 3:
            return 0
        min_len = min(len(s1), len(s2))
        matches = sum(1 for i in range(min_len) if s1[i] == s2[i])
        return (matches / max(len(s1), len(s2))) * 100

    def find_match(self, detected):
        best_match, best_sim = None, 0
        for known in self.product_map.keys():
            sim = self.calculate_similarity(detected, known)
            if sim > best_sim and sim >= 75:
                best_match, best_sim = known, sim
        return best_match, best_sim

    def draw_display(self, frame, detections, ocr_numbers):
        for data, btype, rect, method in detections:
            x, y, w, h = rect
            if data in self.product_map:
                color = (0, 255, 0)
                name, price = self.product_map[data]
                text = f"{name} Rs{price}"
            else:
                match, sim = self.find_match(data)
                if match:
                    color = (0, 255, 255)
                    name, price = self.product_map[match]
                    text = f"{name} ({sim:.0f}%)"
                else:
                    color = (0, 0, 255)
                    text = "Unknown"
            cv2.rectangle(frame, (x, y), (x+w, y+h), color, 2)
            cv2.putText(frame, text, (x, y-10), cv2.FONT_HERSHEY_SIMPLEX, 0.5, color, 2)

        y_pos = 30
        for num in ocr_numbers[:3]:
            if num in self.product_map:
                color = (0, 255, 0)
                name, price = self.product_map[num]
                text = f"OCR: {name} Rs{price}"
            else:
                match, sim = self.find_match(num)
                if match:
                    color = (0, 255, 255)
                    name, price = self.product_map[match]
                    text = f"OCR: {name} ({sim:.0f}%)"
                else:
                    color = (128, 128, 128)
                    text = f"OCR: {num}"
            cv2.putText(frame, text, (10, y_pos), cv2.FONT_HERSHEY_SIMPLEX, 0.5, color, 2)
            y_pos += 25

        status_y = frame.shape[0] - 40
        cv2.putText(frame, f"FPS: {self.fps:.1f}", (10, status_y),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 0), 2)
        cv2.putText(frame, f"Barcode: {self.detection_count}", (150, status_y),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.5, (255, 255, 255), 1)
        cv2.putText(frame, f"OCR: {self.ocr_count}", (300, status_y),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.5, (255, 255, 255), 1)

        ocr_status = "OCR: Running..." if self.ocr_running else "OCR: Ready"
        color = (0, 165, 255) if self.ocr_running else (0, 255, 0)
        cv2.putText(frame, ocr_status, (10, frame.shape[0] - 10),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.5, color, 2)

    def update_fps(self):
        self.frame_count += 1
        now = time.time()
        elapsed = now - self.last_fps_time
        if elapsed > 1.0:
            self.fps = self.frame_count / elapsed
            self.frame_count = 0
            self.last_fps_time = now

    def run(self, show_video=True, enable_ocr=True):
        print(f"\n{'='*60}")
        print(f"Smart Barcode + OCR Detector")
        print(f"{'='*60}")
        
        if self.test_mode:
            print(f"MODE: 🧪 TEST MODE (Laptop Camera)")
            print(f"Detected items will be shown in console")
        else:
            print(f"MODE: 🔧 ESP32 Hardware Mode")
            print(f"ESP32-CAM: {self.esp32cam_ip}")
            print(f"ESP32: {self.esp32_ip}")
        
        print(f"OCR: {'Enabled' if enable_ocr else 'Disabled'}")
        print(f"{'='*60}\n")
        
        if self.test_mode:
            print("Controls:")
            print("  ESC - Exit")
            print("  SPACE - Pause/Resume")
            print("  's' - Save snapshot")
            print("  'o' - Toggle OCR\n")

        paused = False
        current_ocr_results = []
        
        # Open laptop camera in test mode
        if self.test_mode:
            cap = cv2.VideoCapture(0)
            if not cap.isOpened():
                print("❌ Error: Could not open laptop camera")
                return
            print("📷 Laptop camera opened successfully\n")

        try:
            while True:
                if not paused:
                    if self.test_mode:
                        # Read from laptop camera
                        ret, frame = cap.read()
                        if not ret:
                            print("❌ Failed to grab frame from camera")
                            break
                    else:
                        # Read from ESP32-CAM
                        try:
                            response = self.session.get(self.capture_url, timeout=3)
                            response.raise_for_status()
                        except Exception as e:
                            print(f"📡 Error: {e}")
                            time.sleep(1)
                            continue

                        img_array = np.frombuffer(response.content, np.uint8)
                        frame = cv2.imdecode(img_array, cv2.IMREAD_COLOR)
                        if frame is None:
                            continue

                    if frame.shape[1] > 640:
                        frame = cv2.resize(frame, (640, int(frame.shape[0]*640/frame.shape[1])))

                    frame = self.gamma_correct(frame)

                    detections = self.detect_barcode_fast(frame)
                    for data, btype, rect, method in detections:
                        if self.is_recently_detected(data):
                            continue
                        if data in self.product_map:
                            self.detection_count += 1
                            self.send_to_esp32(data, "barcode")
                        else:
                            match, sim = self.find_match(data)
                            if match:
                                self.detection_count += 1
                                self.send_to_esp32(match, f"barcode_match_{sim:.0f}%")

                    if enable_ocr and TESSERACT_AVAILABLE:
                        roi_list = []
                        if detections:
                            for _, _, rect, _ in detections:
                                x, y, w, h = rect
                                y1 = max(0, y + h)
                                y2 = min(frame.shape[0], y + h + int(0.4 * h))
                                roi = frame[y1:y2, x:x+w]
                                if roi.size > 0:
                                    roi_list.append(roi)
                        elif self.ocr_frame_counter >= self.ocr_frame_skip:
                            self.ocr_frame_counter = 0
                            roi_list.append(frame)

                        self.ocr_frame_counter += 1
                        if roi_list and not self.ocr_running:
                            self.start_ocr_async(roi_list[0])

                    ocr_results = self.get_ocr_results()
                    if ocr_results:
                        current_ocr_results = ocr_results
                        for num in ocr_results:
                            if self.is_recently_detected(num):
                                continue
                            if num in self.product_map:
                                self.ocr_count += 1
                                self.send_to_esp32(num, "OCR")
                            else:
                                match, sim = self.find_match(num)
                                if match:
                                    self.ocr_count += 1
                                    self.send_to_esp32(match, f"OCR_match_{sim:.0f}%")

                    if show_video:
                        self.draw_display(frame, detections, current_ocr_results)

                    self.update_fps()

                if show_video:
                    cv2.imshow("ESP32-CAM Smart Scanner", frame)
                    key = cv2.waitKey(1) & 0xFF
                    if key == 27:
                        break
                    elif key == ord(' '):
                        paused = not paused
                        print("PAUSED" if paused else "RESUMED")
                    elif key == ord('s'):
                        cv2.imwrite(f"scan_{int(time.time())}.jpg", frame)
                    elif key == ord('o'):
                        enable_ocr = not enable_ocr
                        print(f"OCR: {'ON' if enable_ocr else 'OFF'}")

                time.sleep(0.03)

        except KeyboardInterrupt:
            print("\nStopping...")
        finally:
            if self.test_mode:
                cap.release()
            if show_video:
                cv2.destroyAllWindows()
            if not self.test_mode:
                self.session.close()
            self.ocr_executor.shutdown(wait=False)
            print(f"\n{'='*60}")
            print(f"Session Stats: Barcode={self.detection_count} | OCR={self.ocr_count}")
            print(f"{'='*60}\n")


if __name__ == "__main__":
    import sys
    
    print("\n" + "="*60)
    print("ESP32-CAM Smart Barcode Scanner")
    print("="*60 + "\n")
    
    if len(sys.argv) == 2 and sys.argv[1].lower() == "test":
        # Test mode with laptop camera
        print("Starting in TEST MODE with laptop camera...\n")
        detector = SmartBarcodeDetector(test_mode=True)
        detector.run(show_video=True, enable_ocr=True)
    elif len(sys.argv) == 3:
        # ESP32 hardware mode
        print("Starting in ESP32 HARDWARE MODE...\n")
        detector = SmartBarcodeDetector(sys.argv[1], sys.argv[2], test_mode=False)
        detector.run(show_video=True, enable_ocr=True)
    else:
        print("USAGE:")
        print("------")
        print("1. ESP32 Hardware Mode:")
        print("   python barcode_detector.py <ESP32CAM_IP> <ESP32_IP>")
        print("   Example: python barcode_detector.py 192.168.1.100 192.168.1.101")
        print()
        print("2. Test Mode (Laptop Camera):")
        print("   python barcode_detector.py test")
        print()
        sys.exit(1)
