# 🛒 Smart Trolley - IoT Shopping Cart System

A complete smart shopping cart system combining hardware and software. ESP32-CAM scans barcodes, Python script detects them with OpenCV, items display on OLED screen, and payment happens via QR code on the cart itself. Built with ESP32 microcontrollers, Python barcode detection, Node.js backend with Razorpay integration, and Next.js frontend. Includes full simulation mode to test without any hardware and laptop camera mode for barcode testing.

**Tech Stack**: ESP32 + ESP32-CAM + Python (OpenCV) + Node.js + Next.js + Razorpay

---

## What This Does

1. **Scan**: ESP32-CAM captures barcodes, Python detects them using OpenCV
2. **Display**: Items show up on OLED screen with price and quantity
3. **Manage**: Use buttons to add/remove items, adjust quantities
4. **Pay**: Press button → QR code appears → Scan with phone → Pay online
5. **Done**: Get bill ID, view receipt anytime on web

## Key Features

**Hardware Side:**
- ESP32-CAM for barcode scanning via camera
- Python script with OpenCV + pyzbar for barcode detection
- OCR support (pytesseract) for damaged/blurry barcodes
- OLED display (128x64) showing cart items
- 4 physical buttons: Scroll, Plus, Minus, Pay
- QR code generation on OLED for payment

**Software Side:**
- Node.js backend with Razorpay payment integration
- Next.js frontend for payment page and bill viewing
- Real-time payment status polling
- Automatic bill generation with IDs (A100, A101...)
- Session management for tracking orders

**Bonus:**
- **Test mode**: Use laptop camera instead of ESP32-CAM
- **Simulation mode**: Test entire system without any hardware
- **Pre-deployed URLs**: Already has working demo backend/frontend in simulation code
- Frame rate limiting to prevent ESP32-CAM overheating
- Fuzzy matching for similar barcodes

---

## Project Structure

---

## Hardware Needed

- ESP32 DevKit (1x) - main controller
- ESP32-CAM AI Thinker (1x) - camera module
- OLED Display 128x64 SH1106 (1x)
- Push Buttons (4x) - Scroll, Plus, Minus, Pay
- Jumper wires & breadboard
- USB cables for programming

**ESP32 Pins:**
- OLED: SDA=GPIO21, SCL=GPIO22
- Buttons: GPIO19, GPIO25, GPIO26, GPIO27

---

## Software Requirements

**For Python Barcode Detector:**
```bash
pip install opencv-python pyzbar pytesseract requests numpy
```
Also install Tesseract OCR (Windows: download installer, Mac: `brew install tesseract`, Linux: `apt install tesseract-ocr`)

**For Arduino (ESP32):**
- Arduino IDE with ESP32 board support
- Libraries: Adafruit GFX, Adafruit SH110X, ArduinoJson

**For Backend/Frontend:**
- Node.js v16+

---

```
Smart Trolley/
├── backend/                    # Node.js backend (deploy to Render)
│   ├── server.js              # Razorpay payment + API
│   └── package.json
│
├── frontend/                   # Next.js frontend (deploy to Vercel)
│   ├── pages/
│   │   ├── index.js           # Bill checker page
│   │   ├── success.js         # Payment success
│   │   └── pay/[sessionId].js # Payment page
│   └── package.json
│
├── Smart Cart Simulation/      # Test without hardware
│   ├── simulation.js          # CLI cart simulator
│   └── package.json
│
├── barcode_detector.py         # Python barcode scanner
├── esp32.ino                   # Main ESP32 code
└── esp32cam.ino                # ESP32-CAM code
```

## Setup Guide

### 1. Backend (Node.js)

**Deploy to Render:**
1. Sign up on render.com
2. Create Web Service, connect GitHub repo
3. Root directory: `backend`
4. Build: `npm install`, Start: `npm start`
5. Add environment variables:
   ```
   RAZORPAY_KEY_ID=your_key
   RAZORPAY_KEY_SECRET=your_secret
   FRONTEND_URL=https://your-vercel-app.vercel.app
   ```

**Or run locally:**
```bash
cd backend
npm install
# Create .env file with above variables
npm start
```

### 2. Frontend (Next.js)

**Deploy to Vercel:**
1. Sign up on vercel.com
2. Import repo, set root to `frontend`
3. Add env variable:
   ```
   NEXT_PUBLIC_BACKEND_URL=https://your-render-backend.onrender.com
   ```

**Or run locally:**
```bash
cd frontend
npm install
# Create .env.local with above variable
npm run dev
```

### 3. ESP32 Code

1. Open `esp32.ino` in Arduino IDE
2. Install libraries: Adafruit GFX, Adafruit SH110X, ArduinoJson
3. Update WiFi and URLs:
   ```cpp
   const char* ssid = "YOUR_WIFI";
   const char* password = "YOUR_PASSWORD";
   const char* backendServer = "https://your-backend.onrender.com";
   const char* frontendUrl = "https://your-frontend.vercel.app";
   ```
4. Select board: ESP32 Dev Module
5. Upload and note the IP address from Serial Monitor

### 4. ESP32-CAM Code

1. Open `esp32cam.ino`
2. Update WiFi:
   ```cpp
   const char* ssid = "YOUR_WIFI";
   const char* password = "YOUR_PASSWORD";
   ```
3. Select board: AI Thinker ESP32-CAM
4. Connect via FTDI (GPIO 0 to GND for programming)
5. Upload, disconnect GPIO 0, reset
6. Note IP from Serial Monitor
7. Test at `http://ESP32CAM_IP/`

### 5. Python Barcode Detector

1. Install dependencies:
   ```bash
   pip install opencv-python pyzbar pytesseract requests numpy
   ```

2. Edit product database in `barcode_detector.py`:
   ```python
   self.product_map = {
       "8906038532990": ("Pepsi", 10.0),
       # Add your products
   }
   ```

3. Run:
   ```bash
   python barcode_detector.py <ESP32CAM_IP> <ESP32_IP>
   ```

## Testing Without Hardware

### Option 1: Simulation Mode

Test the complete cart and payment flow in terminal:

```bash
cd "Smart Cart Simulation"
npm install
npm start
```

The simulation already has demo backend/frontend URLs configured:
```javascript
backendServer = "https://render-trolley.onrender.com"
frontendUrl = "https://smart-trolley-ten.vercel.app"
```

You can use these for testing OR replace with your own deployed URLs.

**How it works:**
- Add items via menu
- Sends order to backend
- Gets payment QR link
- Polls for payment status
- Shows bill ID after payment

### Option 2: Barcode Test Mode

Test barcode scanning with your laptop camera:

```bash
python barcode_detector.py test
```

- Uses webcam instead of ESP32-CAM
- Shows detected items in console
- Supports OCR for blurry barcodes
- Press ESC to exit

## How to Use (Complete Flow)

1. **Start everything:**
   - ESP32-CAM and ESP32 powered on
   - Run: `python barcode_detector.py <CAM_IP> <ESP32_IP>`

2. **Scan products:**
   - Hold barcode near ESP32-CAM
   - Item appears on OLED with price

3. **Manage cart:**
   - Scroll button: Navigate items
   - +/- buttons: Change quantity

4. **Pay:**
   - Press PAY button
   - QR code shows on OLED
   - Scan with phone → Opens payment page
   - Complete payment (UPI/Card/etc)
   - ESP32 shows "Payment Success" + Bill ID

5. **View receipt:**
   - Go to frontend homepage
   - Enter Bill ID
   - See complete bill details

## API Endpoints

**Base URL:** `https://your-backend.onrender.com`

| Endpoint | Method | Description |
|----------|--------|-------------|
| `/api/create-order` | POST | Create new order from ESP32 |
| `/api/session/:sessionId` | GET | Check payment status |
| `/api/create-razorpay-order` | POST | Create Razorpay payment |
| `/api/verify-payment` | POST | Verify payment signature |
| `/api/bill/:billId` | GET | Get bill details |
| `/api/bills` | GET | Get all bills |

## Common Issues

**ESP32-CAM not connecting:**
- Check power supply (needs 5V 2A)
- Verify WiFi is 2.4GHz (not 5GHz)
- Remove GPIO 0 from GND after uploading

**OLED not showing:**
- Check I2C wiring (SDA=21, SCL=22)
- Verify address is 0x3C

**Barcode not detected:**
- Improve lighting
- Hold barcode steady
- Try OCR mode for damaged codes

**Payment not confirming:**
- Check backend logs
- Verify Razorpay keys
- Make sure ESP32 has internet

## Adding Products

Edit `barcode_detector.py`:
```python
self.product_map = {
    "BARCODE_NUMBER": ("Product Name", Price),
}
```

---

Made with ❤️ for IoT and automation
