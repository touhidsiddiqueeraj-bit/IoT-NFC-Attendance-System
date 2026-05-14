# 📡 NFC Attendance System

A low-cost, self-contained attendance logger built on the **ESP8266** with an **RC522 RFID reader** and **0.96" OLED display**. Attendance records are pushed to **Google Sheets** via a Google Apps Script web app — no server, no database, no subscription.

> Total hardware cost: ~$4–6 USD

---

## ✨ Features

- **Three operating modes** — Setup, Operation, Registration — managed by a simple state machine
- **Captive-portal Wi-Fi config** — connect, open a browser, done. No re-flashing ever needed
- **Physical master key** — one NFC card acts as an admin key to enter/exit registration mode
- **Register up to 10 cards per session** with live 0–10 counter on the display
- **Real-time NTP clock** shown in operation mode (UTC+6 by default, configurable)
- **Google Sheets backend** — attendance log, member registry, and unknown-card log in one spreadsheet
- **Persistent config** stored in EEPROM — survives power cycles and reboots
- **Fully offline-configurable** — master card is set by scanning, not by code

---

## 🧰 Hardware

| Component | Qty |
|---|---|
| ESP8266 NodeMCU or Wemos D1 Mini | 1 |
| RC522 RFID module + MIFARE cards/tags | 1 module + cards |
| 0.96" I2C OLED display (SSD1306, 128×64) | 1 |
| Micro-USB cable + 5V power supply | 1 |
| Jumper wires / breadboard | — |

---

## 🔌 Wiring

### RC522 → ESP8266

| RC522 | ESP8266 |
|---|---|
| SDA | D8 (GPIO15) |
| SCK | D5 (GPIO14) |
| MOSI | D7 (GPIO13) |
| MISO | D6 (GPIO12) |
| RST | D3 (GPIO0) |
| 3.3V | 3.3V |
| GND | GND |

### OLED (I2C) → ESP8266

| OLED | ESP8266 |
|---|---|
| SDA | D2 (GPIO4) |
| SCL | D1 (GPIO5) |
| VCC | 3.3V or 5V |
| GND | GND |

---

## 📁 File Structure

```
├── nfc_attendance.ino   # ESP8266 firmware (Arduino)
├── Code.gs              # Google Apps Script backend
└── README.md
```

---

## 🚀 Getting Started

### 1. Google Apps Script Setup

1. Create a new Google Sheet at [sheets.google.com](https://sheets.google.com)
2. Open **Extensions → Apps Script**
3. Delete the default code and paste the contents of `Code.gs`
4. Select the `setupSheets` function and click **Run** — grant permissions when prompted
5. Go to **Deploy → New Deployment**
   - Type: **Web App**
   - Execute as: **Me**
   - Who has access: **Anyone**
6. Click **Deploy** and copy the Web App URL
7. **Shorten the URL** using [tinyurl.com](https://tinyurl.com) or similar (the URL must fit in 63 characters for the setup page)

### 2. Arduino IDE Setup

1. Install [Arduino IDE 2.x](https://www.arduino.cc/en/software)
2. Add the ESP8266 board URL under **File → Preferences → Additional Boards Manager URLs**:
   ```
   https://arduino.esp8266.com/stable/package_esp8266com_index.json
   ```
3. Install **esp8266 by ESP8266 Community** via Boards Manager
4. Select board: `NodeMCU 1.0 (ESP-12E Module)` or `LOLIN(Wemos) D1 R2 & mini`

### 3. Install Libraries

Install all of the following via **Sketch → Include Library → Manage Libraries**:

| Library | Author |
|---|---|
| MFRC522 | GithubCommunity |
| Adafruit SSD1306 | Adafruit |
| Adafruit GFX Library | Adafruit |
| ArduinoJson (v6) | Benoit Blanchon |
| NTPClient | Fabrice Weinberg |

> `ESP8266WiFi`, `ESP8266HTTPClient`, `ESP8266WebServer`, `DNSServer`, and `EEPROM` are bundled with the ESP8266 board package — no separate install needed.

### 4. Flash the Firmware

1. Open `nfc_attendance.ino` in the Arduino IDE
2. Connect the ESP8266 via USB
3. Click **Upload** (Ctrl+U)
4. Open **Serial Monitor** at 115200 baud to observe boot logs

---

## ⚙️ Operating Modes

### 🔧 Setup Mode
Triggered when no Wi-Fi credentials or GAS URL are saved, or if Wi-Fi fails to connect within 30 seconds.

**OLED:** thick border square + "SETUP MODE" + AP name + IP address

1. Connect to Wi-Fi network: **`NFC-Setup`** (no password)
2. Open any URL in a browser — it redirects to the config page automatically
3. Enter your Wi-Fi SSID, password, and the (shortened) GAS URL
4. Tap **Save & Restart** — the device reboots and connects

---

### 🕐 Operation Mode
Normal running state. The OLED shows the current time and day of week via NTP.

- **Known card scanned** → attendance logged to Google Sheets, filled white square confirms on screen
- **Unknown card scanned** → logged to the "Unknown Scans" sheet
- **Master card scanned** → enters Registration Mode

---

### 📋 Registration Mode
Activated by scanning the master card in Operation Mode.

**OLED:** large counter (0–10) + "REGISTRATION" + "Master = exit"

- Each new card scanned is sent to GAS with `action=register` and added to the Members sheet
- Counter increments from 0 to 10
- Scan the master card again (or reach 10) to exit back to Operation Mode
- After exiting, open the **Members** sheet and fill in **Name** and **Position** for each yellow-highlighted row

---

## 🗂️ Google Sheets Structure

Three sheets are created automatically by `setupSheets()`:

**Members**
| Card UID | Name | Position | Registered On |
|---|---|---|---|
| A1B2C3D4 | *(fill in)* | *(fill in)* | 2025-01-01 12:00:00 |

**Attendance**
| Timestamp | Card UID | Name | Position |
|---|---|---|---|
| 2025-01-15 09:03:12 | A1B2C3D4 | Alice | Engineer |

**Unknown Scans**
| Timestamp | Card UID |
|---|---|
| 2025-01-15 09:10:44 | FF00AA11 |

---

## 🔑 First-Time Commissioning

```
1. Deploy GAS web app → copy & shorten URL
2. Flash firmware to ESP8266
3. Power on → OLED shows SETUP MODE (thick border)
4. Connect to "NFC-Setup" Wi-Fi
5. Open browser → fill in credentials → Save & Restart
6. Device connects → OLED shows clock (Operation Mode)
7. Scan ANY card → it becomes the MASTER KEY (saved to EEPROM)
8. Scan master card → Registration Mode (counter: 0)
9. Scan each member card → counter increments
10. Scan master card → exits Registration Mode
11. Open Members sheet → fill in Name & Position for yellow rows
12. ✅ System is live
```

---

## 🛠️ Troubleshooting

| Problem | Fix |
|---|---|
| OLED blank | Check I2C address: `0x3C` (default) or try `0x3D`. Verify SDA/SCL wiring. |
| Card not detected | Confirm SPI wiring, especially SS on D8. RC522 must be on 3.3V. |
| Always enters Setup Mode | Wrong Wi-Fi credentials or weak signal. Redo setup. |
| HTTP error or timeout | GAS URL may be expired. Redeploy and update via setup page. |
| Clock shows wrong time | Change UTC offset in firmware: `NTPClient ntpClient(..., 6*3600, ...)` |
| No name in attendance log | Fill in Name/Position in the Members sheet for that card's row. |
| Need to reset all config | Add `EEPROM.write(0,0); EEPROM.commit();` to `setup()`, flash once, then remove and reflash. |

---

## 🔧 Configuration

All tuneable constants are at the top of `nfc_attendance.ino`:

```cpp
// Timezone offset in seconds (6*3600 = UTC+6, Bangladesh)
NTPClient ntpClient(ntpUDP, "pool.ntp.org", 6*3600, 60000);

// Max cards per registration session
#define MAX_CARDS 10

// Minimum time between two scans (ms)
#define SCAN_GAP 2000
```

In `Code.gs`:
```js
const CONFIG = {
  timezone: "Asia/Dhaka",   // Change for your region
  ...
};
```

---

## 📄 License

MIT — free to use, modify, and distribute.

---

## 🙏 Acknowledgements

- [MFRC522 Arduino Library](https://github.com/miguelbalboa/rfid)
- [Adafruit SSD1306](https://github.com/adafruit/Adafruit_SSD1306)
- [NTPClient](https://github.com/arduino-libraries/NTPClient)
- [ArduinoJson](https://arduinojson.org)
