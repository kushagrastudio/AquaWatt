# AquaWatt 💧⚡

**Smart Water & Energy Monitoring System** — Built by **Team Bahaav**

AquaWatt is an integrated hardware-and-web monitoring solution designed to track, analyze, and visualize water and power consumption metrics in real time. It pairs an embedded microcontroller system featuring dual OLED displays with a clean, browser-based monitoring portal.

---

## 📁 Repository Structure

| File | Description |
| :--- | :--- |
| `aquawatt_dual_oled (1).ino` | Embedded C++/Arduino firmware for sensor data acquisition and dual OLED display output. |
| `IITI PORTAL.html` | Standalone web interface (*AquaWatt Portal*) for viewing system telemetry and consumption data. |
| `README.md` | Project documentation and setup guide. |

---

## ✨ Key Features

- **Dual-OLED Hardware Telemetry:** Real-time local readout of water and energy parameters directly on the device via dual OLED screens.
- **Lightweight Web Portal:** Clean, high-contrast web dashboard (`IITI PORTAL.html`) accessible from any modern browser without complex backend dependencies.
- **Integrated Resource Tracking:** Unified monitoring of both water flow/usage and electrical power metrics in a single ecosystem.

---

## 🚀 Getting Started

### 1. Hardware & Firmware Setup
1. Open `aquawatt_dual_oled (1).ino` in the **Arduino IDE** (or PlatformIO).
2. Install the required OLED display libraries (e.g., `Adafruit_GFX` and `Adafruit_SSD1306` / `U8g2`, depending on your display driver).
3. Select your target board and COM port, then click **Upload**.

### 2. Web Portal Setup
1. Clone or download this repository:
   ```bash
   git clone [https://github.com/kushagrastudio/AquaWatt.git](https://github.com/kushagrastudio/AquaWatt.git)
