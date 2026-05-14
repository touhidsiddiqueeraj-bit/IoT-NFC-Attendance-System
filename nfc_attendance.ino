/*
 * ╔══════════════════════════════════════════════════════════╗
 * ║         NFC Attendance System — ESP8266 Firmware         ║
 * ╠══════════════════════════════════════════════════════════╣
 * ║  Hardware:  ESP8266 (NodeMCU / Wemos D1 Mini)           ║
 * ║             RC522 RFID Reader                            ║
 * ║             0.96" OLED (SSD1306, I2C, 128×64)           ║
 * ╠══════════════════════════════════════════════════════════╣
 * ║  Wiring:                                                  ║
 * ║   RC522  →  ESP8266                                      ║
 * ║   SDA    →  D8 (GPIO15)                                  ║
 * ║   SCK    →  D5 (GPIO14)                                  ║
 * ║   MOSI   →  D7 (GPIO13)                                  ║
 * ║   MISO   →  D6 (GPIO12)                                  ║
 * ║   RST    →  D3 (GPIO0)                                   ║
 * ║   3.3V / GND → 3.3V / GND                               ║
 * ║                                                           ║
 * ║   OLED (I2C) → ESP8266                                   ║
 * ║   SDA → D2 (GPIO4)   SCL → D1 (GPIO5)                   ║
 * ╠══════════════════════════════════════════════════════════╣
 * ║  Arduino Library Manager:                                 ║
 * ║   MFRC522 · Adafruit SSD1306 · Adafruit GFX             ║
 * ║   ArduinoJson v6 · NTPClient (Fabrice Weinberg)          ║
 * ║  (WiFi/HTTP/WebServer/DNS/EEPROM bundled w/ ESP8266)     ║
 * ╚══════════════════════════════════════════════════════════╝
 */

#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266WebServer.h>
#include <WiFiClientSecure.h>
#include <DNSServer.h>
#include <EEPROM.h>
#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFiUdp.h>
#include <NTPClient.h>

// ─── Pins ────────────────────────────────────────────────────────────────────
#define RC522_SS   15
#define RC522_RST   0
#define OLED_SDA    4
#define OLED_SCL    5

// ─── OLED ────────────────────────────────────────────────────────────────────
#define SW 128
#define SH  64
Adafruit_SSD1306 oled(SW, SH, &Wire, -1);

// ─── RFID ────────────────────────────────────────────────────────────────────
MFRC522 rfid(RC522_SS, RC522_RST);

// ─── NTP  (UTC+6 Bangladesh) ─────────────────────────────────────────────────
WiFiUDP ntpUDP;
NTPClient ntpClient(ntpUDP, "pool.ntp.org", 6*3600, 60000);

// ─── EEPROM layout ───────────────────────────────────────────────────────────
//  0        : valid flag 0xAB
//  1–64     : SSID
//  65–128   : Password
//  129–192  : GAS URL
//  193–200  : Master UID (≤8 bytes)
//  201      : Master UID length
#define EEPROM_SZ   210
#define EE_FLAG     0xAB
#define EE_SSID     1
#define EE_PASS     65
#define EE_URL      129
#define EE_MUID     193
#define EE_MLEN     201

struct Cfg {
  char ssid[64], pass[64], url[64];
  byte mUID[8];
  byte mLen;
  bool valid;
} cfg;

// ─── Web/DNS ─────────────────────────────────────────────────────────────────
ESP8266WebServer web(80);
DNSServer        dns;

// ─── State ───────────────────────────────────────────────────────────────────
enum Mode { SETUP, OPERATION, REGISTRATION } mode = SETUP;
int  regCount = 0;
#define MAX_CARDS 10
unsigned long lastScan = 0;
#define SCAN_GAP 2000

// ─── Helpers fwd ─────────────────────────────────────────────────────────────
void loadCfg(); void saveCfg();
bool wifiConnect();
void enterSetup(); void enterOperation();
void onCard();
String uid2str(byte*, byte);
bool isMaster(byte*, byte);
void gasGet(String action, String uid);
// Display
void dSetup(); void dClock(); void dSquare(bool filled, int ms);
void dReg(); void dMsg(String, String="", int=0);
// Portal
void startPortal(); void stopPortal();
void hRoot(); void hSave(); void hRedir();

// ════════════════════════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);
  EEPROM.begin(EEPROM_SZ);
  SPI.begin();
  rfid.PCD_Init();
  Wire.begin(OLED_SDA, OLED_SCL);

  if (!oled.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("OLED fail")); while(1) delay(100);
  }
  oled.clearDisplay(); oled.setTextColor(SSD1306_WHITE); oled.display();

  loadCfg();

  if (strlen(cfg.ssid)==0 || strlen(cfg.url)==0) { enterSetup(); return; }

  dMsg("Connecting...", cfg.ssid, 0);
  if (wifiConnect()) { enterOperation(); }
  else { dMsg("WiFi Failed","Setup Mode",2000); enterSetup(); }
}

// ════════════════════════════════════════════════════════════════════════════
void loop() {
  if (mode == SETUP) { dns.processNextRequest(); web.handleClient(); return; }
  if (mode == OPERATION) { ntpClient.update(); dClock(); }

  if (millis()-lastScan < SCAN_GAP) return;
  if (!rfid.PICC_IsNewCardPresent())  return;
  if (!rfid.PICC_ReadCardSerial())    return;
  lastScan = millis();
  onCard();
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

// ════════════════════════════════════════════════════════════════════════════
// CARD HANDLER
// ════════════════════════════════════════════════════════════════════════════
void onCard() {
  byte *uid = rfid.uid.uidByte, len = rfid.uid.size;
  String id = uid2str(uid, len);
  Serial.println("Scan: "+id);

  // First boot: first card becomes master
  if (cfg.mLen == 0) {
    memcpy(cfg.mUID, uid, len); cfg.mLen = len; cfg.valid = true;
    saveCfg();
    dMsg("Master Set!", id, 2500);
    return;
  }

  // Master card toggles registration mode
  if (isMaster(uid, len)) {
    if (mode == OPERATION) {
      mode = REGISTRATION; regCount = 0; dReg();
      Serial.println("→ REGISTRATION");
    } else {
      mode = OPERATION;
      dMsg("Done", String(regCount)+" card(s)", 2000);
      Serial.println("← OPERATION. Reg'd: "+String(regCount));
    }
    return;
  }

  if (mode == OPERATION) {
    gasGet("attendance", id);
    dSquare(true, 1500);
    return;
  }

  if (mode == REGISTRATION) {
    if (regCount >= MAX_CARDS) {
      dMsg("Max 10","Exiting...",2000); mode = OPERATION; return;
    }
    gasGet("register", id);
    regCount++;
    dReg();
  }
}

// ════════════════════════════════════════════════════════════════════════════
// NETWORK
// ════════════════════════════════════════════════════════════════════════════
bool wifiConnect() {
  WiFi.mode(WIFI_STA); WiFi.begin(cfg.ssid, cfg.pass);
  unsigned long t = millis();
  while (WiFi.status()!=WL_CONNECTED && millis()-t<30000) { delay(300); Serial.print("."); }
  Serial.println();
  return WiFi.status()==WL_CONNECTED;
}

void gasGet(String action, String uid) {
  if (WiFi.status()!=WL_CONNECTED) return;
  WiFiClientSecure client; client.setInsecure();
  HTTPClient http;
  String url = String(cfg.url)+"?action="+action+"&uid="+uid;
  Serial.println("→ "+url);
  if (http.begin(client, url)) {
    int c = http.GET();
    Serial.println("HTTP "+String(c)+": "+http.getString());
    http.end();
  }
}

// ════════════════════════════════════════════════════════════════════════════
// MODE TRANSITIONS
// ════════════════════════════════════════════════════════════════════════════
void enterSetup() {
  mode = SETUP; WiFi.disconnect(true); delay(100);
  startPortal(); dSetup();
  Serial.println("→ SETUP MODE");
}

void enterOperation() {
  mode = OPERATION; ntpClient.begin(); ntpClient.update();
  Serial.println("→ OPERATION MODE");
}

// ════════════════════════════════════════════════════════════════════════════
// DISPLAY
// ════════════════════════════════════════════════════════════════════════════
void dSetup() {
  oled.clearDisplay();
  for (int i=0;i<4;i++) oled.drawRect(i,i,SW-2*i,SH-2*i,SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setCursor(22,10); oled.print("SETUP MODE");
  oled.setCursor(8,24);  oled.print("WiFi: NFC-Setup");
  oled.setCursor(8,36);  oled.print("192.168.4.1");
  oled.setCursor(8,50);  oled.print("Open browser");
  oled.display();
}

void dClock() {
  static unsigned long last=0; if (millis()-last<1000) return; last=millis();
  const char* days[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
  String t = ntpClient.getFormattedTime(); int d = ntpClient.getDay();
  oled.clearDisplay();
  oled.setTextSize(2);
  int16_t x,y; uint16_t w,h;
  oled.getTextBounds(t,0,0,&x,&y,&w,&h);
  oled.setCursor((SW-w)/2,16); oled.print(t);
  oled.setTextSize(1);
  oled.getTextBounds(days[d],0,0,&x,&y,&w,&h);
  oled.setCursor((SW-w)/2,48); oled.print(days[d]);
  oled.display();
}

void dSquare(bool filled, int ms) {
  oled.clearDisplay();
  int s=40, ox=(SW-s)/2, oy=(SH-s)/2;
  if (filled) oled.fillRect(ox,oy,s,s,SSD1306_WHITE);
  else         oled.drawRect(ox,oy,s,s,SSD1306_WHITE);
  oled.display(); if (ms>0) delay(ms);
}

void dReg() {
  oled.clearDisplay();
  oled.setTextSize(1); oled.setCursor(16,3); oled.print("REGISTRATION");
  oled.drawLine(0,14,SW,14,SSD1306_WHITE);
  oled.setTextSize(4);
  String n=String(regCount);
  int16_t x,y; uint16_t w,h;
  oled.getTextBounds(n,0,0,&x,&y,&w,&h);
  oled.setCursor((SW-w)/2,18); oled.print(n);
  oled.setTextSize(1); oled.setCursor(8,56); oled.print("Master = exit");
  oled.display();
}

void dMsg(String l1, String l2, int ms) {
  oled.clearDisplay(); oled.setTextSize(1);
  int16_t x,y; uint16_t w,h;
  int yy = l2.length()>0 ? 18 : 28;
  oled.getTextBounds(l1.c_str(),0,0,&x,&y,&w,&h);
  oled.setCursor((SW-w)/2,yy); oled.print(l1);
  if (l2.length()>0) {
    oled.getTextBounds(l2.c_str(),0,0,&x,&y,&w,&h);
    oled.setCursor((SW-w)/2,40); oled.print(l2);
  }
  oled.display(); if (ms>0) delay(ms);
}

// ════════════════════════════════════════════════════════════════════════════
// CAPTIVE PORTAL
// ════════════════════════════════════════════════════════════════════════════
void startPortal() {
  WiFi.mode(WIFI_AP); WiFi.softAP("NFC-Setup"); delay(200);
  dns.start(53,"*",WiFi.softAPIP());
  web.on("/",HTTP_GET,hRoot); web.on("/save",HTTP_POST,hSave);
  web.onNotFound(hRedir); web.begin();
  Serial.print("AP: "); Serial.println(WiFi.softAPIP());
}

void stopPortal() {
  web.stop(); dns.stop(); WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA);
}

void hRedir() {
  web.sendHeader("Location","http://192.168.4.1/",true);
  web.send(302,"text/plain","");
}

void hRoot() {
  web.send(200,"text/html", R"RAW(<!DOCTYPE html>
<html><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>NFC Setup</title><style>
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:sans-serif;background:#0f0f0f;color:#ddd;display:flex;
     justify-content:center;align-items:center;min-height:100vh;padding:16px}
.c{background:#191919;border:1px solid #2c2c2c;border-radius:14px;padding:28px;width:100%;max-width:370px}
h2{color:#f5c842;font-size:1.2rem;margin-bottom:4px}
.s{font-size:.8rem;color:#666;margin-bottom:22px}
label{display:block;font-size:.82rem;color:#aaa;margin-bottom:5px}
input{width:100%;padding:10px 12px;background:#222;border:1px solid #363636;
      border-radius:7px;color:#eee;font-size:.95rem;margin-bottom:16px}
input:focus{outline:none;border-color:#f5c842}
button{width:100%;padding:12px;background:#f5c842;border:none;border-radius:7px;
       font-size:1rem;font-weight:700;color:#111;cursor:pointer}
button:hover{background:#d4a800}
.n{font-size:.75rem;color:#555;margin-top:16px;line-height:1.6}
</style></head><body><div class="c">
<h2>&#x1F4F6; NFC Attendance Setup</h2>
<p class="s">Configure Wi-Fi and Google Apps Script URL</p>
<form method="POST" action="/save">
  <label>Wi-Fi Network (SSID)</label>
  <input name="ssid" placeholder="Network name" required maxlength="63">
  <label>Wi-Fi Password</label>
  <input name="pass" type="password" placeholder="Leave blank if open" maxlength="63">
  <label>Google Apps Script URL</label>
  <input name="url" placeholder="https://script.google.com/macros/s/..." required maxlength="63">
  <button type="submit">Save &amp; Restart</button>
</form>
<p class="n">&#x26A0; After reboot, <strong>scan any card first</strong> to register it as the master key.</p>
</div></body></html>)RAW");
}

void hSave() {
  if (!web.hasArg("ssid")||!web.hasArg("url")) { web.send(400,"text/plain","Missing fields"); return; }
  web.arg("ssid").toCharArray(cfg.ssid,64);
  web.arg("pass").toCharArray(cfg.pass,64);
  web.arg("url").toCharArray(cfg.url,64);
  cfg.mLen=0; cfg.valid=false;
  saveCfg();
  web.send(200,"text/html",R"RAW(<!DOCTYPE html>
<html><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Saved</title><style>
body{font-family:sans-serif;background:#0f0f0f;color:#ddd;display:flex;
     justify-content:center;align-items:center;min-height:100vh}
.c{background:#191919;border-radius:14px;padding:32px;text-align:center}
h2{color:#4caf50}p{color:#888;margin-top:10px}
</style></head><body><div class="c">
<h2>&#x2714; Saved!</h2><p>Rebooting in 2 seconds&hellip;</p>
</div></body></html>)RAW");
  delay(2000); stopPortal(); ESP.restart();
}

// ════════════════════════════════════════════════════════════════════════════
// EEPROM
// ════════════════════════════════════════════════════════════════════════════
void loadCfg() {
  if (EEPROM.read(0)!=EE_FLAG) { memset(&cfg,0,sizeof(cfg)); return; }
  for(int i=0;i<64;i++) cfg.ssid[i]=EEPROM.read(EE_SSID+i);
  for(int i=0;i<64;i++) cfg.pass[i]=EEPROM.read(EE_PASS+i);
  for(int i=0;i<64;i++) cfg.url[i] =EEPROM.read(EE_URL +i);
  for(int i=0;i<8; i++) cfg.mUID[i]=EEPROM.read(EE_MUID+i);
  cfg.mLen  = EEPROM.read(EE_MLEN);
  cfg.valid = (cfg.mLen>0 && strlen(cfg.url)>0);
  Serial.println("Config OK. SSID:"+String(cfg.ssid)+" mLen:"+String(cfg.mLen));
}

void saveCfg() {
  EEPROM.write(0,EE_FLAG);
  for(int i=0;i<64;i++) EEPROM.write(EE_SSID+i, cfg.ssid[i]);
  for(int i=0;i<64;i++) EEPROM.write(EE_PASS+i, cfg.pass[i]);
  for(int i=0;i<64;i++) EEPROM.write(EE_URL +i, cfg.url[i]);
  for(int i=0;i<8; i++) EEPROM.write(EE_MUID+i, cfg.mUID[i]);
  EEPROM.write(EE_MLEN, cfg.mLen);
  EEPROM.commit();
  Serial.println("Config saved.");
}

// ════════════════════════════════════════════════════════════════════════════
// UTILITY
// ════════════════════════════════════════════════════════════════════════════
String uid2str(byte *uid, byte len) {
  String s="";
  for(byte i=0;i<len;i++) { if(uid[i]<0x10) s+="0"; s+=String(uid[i],HEX); }
  s.toUpperCase(); return s;
}

bool isMaster(byte *uid, byte len) {
  if(len!=cfg.mLen) return false;
  for(byte i=0;i<len;i++) if(uid[i]!=cfg.mUID[i]) return false;
  return true;
}
