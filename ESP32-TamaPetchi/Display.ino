// CYD (ESP32-2432S028R) screen + touch for TamaPetchi.
// Pins follow witnessmenow/ESP32-Cheap-Yellow-Display; TFT pins live in TFT_eSPI's User_Setup.h.
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include "berry_body.h"

#define XPT2046_IRQ 36
#define XPT2046_MOSI 32
#define XPT2046_MISO 39
#define XPT2046_CLK 25
#define XPT2046_CS 33

TFT_eSPI tft;
SPIClass touchSPI(HSPI);  // TFT_eSPI uses VSPI on core 3.x; sharing it breaks touch
XPT2046_Touchscreen ts(XPT2046_CS, XPT2046_IRQ);

const char* btnNames[] = {"Feed", "Play", "Clean", "Sleep", "Heal"};
void (*btnActions[])() = {handleFeed, handlePlay, handleClean, handleSleep, handleHeal};
const int SCR_W = 240, BTN_COUNT = 5, BTN_Y = 278, BTN_H = 42;  // portrait 240x320
String lastDrawn;
unsigned long lastTouch = 0;
TFT_eSprite spr(&tft);
const int SPR_X = (240 - 165) / 2, SPR_Y = 22, SPR_W = 165, SPR_H = 172;

void displaySetup() {
  // Touch before tft.init(), same order as the CYD repo's TouchTest.
  touchSPI.begin(XPT2046_CLK, XPT2046_MISO, XPT2046_MOSI, XPT2046_CS);
  ts.begin(touchSPI);
  ts.setRotation(1);
  tft.init();
  tft.setRotation(0);  // 240x320 portrait
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawCentreString("TamaPetchi", 120, 130, 4);
  tft.drawCentreString("Connecting to WiFi...", 120, 170, 2);
  spr.createSprite(SPR_W, SPR_H);  // ~56 KB RAM
  spr.setSwapBytes(true);
}

void displayWifiSetup(const char* ap) {  // shown while the WiFi setup network is open
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawCentreString("WiFi setup", 120, 90, 4);
  tft.drawCentreString("On your phone, join WiFi:", 120, 140, 2);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.drawCentreString(ap, 120, 162, 2);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawCentreString("then pick your home WiFi", 120, 190, 2);
  tft.drawCentreString("(or open 192.168.4.1)", 120, 210, 2);
}

void drawBar(int y, const char* label, int v, uint16_t color) {  // one 16 px row: label + bar
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(label, 4, y, 2);
  tft.drawRect(62, y + 3, 174, 10, TFT_DARKGREY);
  tft.fillRect(63, y + 4, 172, 8, TFT_BLACK);
  tft.fillRect(63, y + 4, 172 * constrain(v, 0, 100) / 100, 8, v < 20 ? TFT_RED : color);
}

// Eye styles copied from berry-bot-avatars' fruit-avatar.js; units are scaled to screen pixels.
// The pet is drawn into an off-screen sprite each frame, then pushed in one go (no flicker).
const float K = BERRY_W / 100.0, U = 0.9 * K;  // svg unit -> px, eye unit (eyes.size 0.9) -> px
const uint16_t EYE_C = 0x10A2;                 // #151515
unsigned long blinkAt = 3000, lastFrame = 0;

void curve(float cx, float cy, float sy, float x0, float y0, float qx, float qy, float x1, float y1) {
  float px = cx + x0 * U, py = cy + y0 * U * sy;  // quadratic bezier as short thick segments
  for (int i = 1; i <= 8; i++) {
    float t = i / 8.0, m = 1 - t;
    float nx = cx + (m * m * x0 + 2 * m * t * qx + t * t * x1) * U, ny = cy + (m * m * y0 + 2 * m * t * qy + t * t * y1) * U * sy;
    spr.drawWideLine(px, py, nx, ny, 2.2 * U, EYE_C);
    px = nx; py = ny;
  }
}

// sy: vertical eye scale, used for blinking (1 = open).
void drawEye(float cx, float cy, const String& style, float sy) {
  if (sy < 0.35 && style != "happy" && style != "sleepy" && style != "x") { curve(cx, cy, 1, -3, 0, 0, 0.5, 3, 0); return; }
  if (style == "oval") spr.fillEllipse(cx, cy, 2.2 * U, 5 * U * sy, EYE_C);
  else if (style == "dot") spr.fillEllipse(cx, cy, 2.8 * U, 2.8 * U * sy, EYE_C);
  else if (style == "happy") curve(cx, cy, 1, -4, 2, 0, -5, 4, 2);
  else if (style == "sleepy") curve(cx, cy, 1, -4, 0, 0, 4, 4, 0);
  else if (style == "sparkle") { spr.fillEllipse(cx, cy, 3 * U, 4.4 * U * sy, EYE_C); spr.fillCircle(cx - U, cy - 1.8 * U * sy, 1.1 * U, TFT_WHITE); }
  else if (style == "wide") { spr.fillEllipse(cx, cy, 4.4 * U, 4.4 * U * sy, TFT_WHITE); spr.fillCircle(cx, cy, 2.2 * U * sy, EYE_C); }
  else if (style == "x") { curve(cx, cy, 1, -3, -3, 0, 0, 3, 3); curve(cx, cy, 1, -3, 3, 0, 0, 3, -3); }
}

// Action animations (Feed / Play / Clean / Heal), ~2.5 s, triggered when that stat goes up.
char anim = 0;
unsigned long animStart = 0;
const unsigned long ANIM_MS = 2500;
int prevStats[4] = {-1, -1, -1, -1};  // hunger, happiness, cleanliness, health

void startAnim(char a) { anim = a; animStart = millis(); }

void detectAction() {
  int now[4] = {pet.hunger, pet.happiness, pet.cleanliness, pet.health};
  if (prevStats[0] >= 0) {
    if (now[2] > prevStats[2]) startAnim('C');       // clean also adds health, so check it first
    else if (now[0] > prevStats[0]) startAnim('F');
    else if (now[1] > prevStats[1]) startAnim('P');
    else if (now[3] > prevStats[3]) startAnim('H');
  }
  memcpy(prevStats, now, sizeof(now));
}

void star(int x, int y, int r, uint16_t c) {  // 4-point sparkle
  spr.drawWideLine(x - r, y, x + r, y, 2, c);
  spr.drawWideLine(x, y - r, x, y + r, 2, c);
  spr.drawLine(x - r / 2, y - r / 2, x + r / 2, y + r / 2, c);
  spr.drawLine(x - r / 2, y + r / 2, x + r / 2, y - r / 2, c);
}

void heart(int x, int y, int r, uint16_t c) {
  spr.fillCircle(x - r / 2, y, r / 2 + 1, c);
  spr.fillCircle(x + r / 2, y, r / 2 + 1, c);
  spr.fillTriangle(x - r - 1, y + 1, x + r + 1, y + 1, x, y + r + 3, c);
}

void plus(int x, int y, int r, uint16_t c) {
  spr.fillRect(x - r, y - r / 3, 2 * r, 2 * r / 3 + 1, c);
  spr.fillRect(x - r / 3, y - r, 2 * r / 3 + 1, 2 * r, c);
}

void drawPet(unsigned long t) {
  String s = pet.state, eyes =
    s == "dead" ? "x" : s == "sleeping" ? "sleepy" : (s == "eating" || s == "playing") ? "happy" :
    s == "sick" ? "wide" : (s == "hungry" || pet.happiness < 30) ? "dot" : pet.happiness > 70 ? "sparkle" : "oval";

  // Motion like mountFruit(): bob + sway; faster when playing, slow when sleeping, still when dead.
  float speed = s == "playing" ? 2.2 : s == "sleeping" ? 0.4 : s == "dead" ? 0 : 0.9;
  float a = t / 650.0 * speed;
  float bob = sin(a) * 3 * K * (s == "playing" ? 1.6 : 1);
  float sway = (s == "sick" ? sin(t / 90.0) * 0.6 : sin(a * 0.5) * 1.2) * K;  // sick = shivering

  float p = anim ? (t - animStart) / (float)ANIM_MS : 0;
  if (anim && p >= 1) { anim = 0; p = 0; }
  if (anim == 'P') { bob = -fabsf(sin(p * 3 * PI)) * 26; sway = sin(p * 6 * PI) * 4; eyes = "happy"; }  // 3 jumps
  if (anim == 'F') { bob = p > 0.35 && p < 0.85 ? sin(t / 60.0) * 2 : bob; eyes = p > 0.3 ? "happy" : "wide"; }
  if (anim == 'C') { sway = p < 0.75 ? sin(t / 50.0) * 4 : sway; eyes = p < 0.75 ? "happy" : "sparkle"; }
  if (anim == 'T') { bob = 3 * K + sin(t / 300.0); sway = sin(p * 4 * PI) * 3; eyes = "sleepy"; }  // droops + shakes head
  if (anim == 'H') { bob = -sin(p * PI) * 10; eyes = p < 0.5 ? "sleepy" : "sparkle"; }

  float sy = 1;  // blink
  if (t > blinkAt) {
    float p = (t - blinkAt) / 140.0;
    if (p > 2) blinkAt = t + 2000 + random(4000);
    else sy = max(0.1f, fabsf(1 - p));
  }

  spr.fillSprite(TFT_BLACK);
  int ix = (SPR_W - BERRY_W) / 2 + sway, iy = 6 + bob;
  float shadow = 26 * K * (0.85 + (bob / (3 * K) + 1) / 2 * 0.15);
  spr.fillEllipse(SPR_W / 2, iy + 94 * K - bob, shadow, 3.5 * K, 0x2104);  // shadow stays on the floor
  spr.pushImage(ix, iy, BERRY_W, BERRY_H, (uint16_t*)berryBody, (uint16_t)0x0000);  // black = transparent
  float ey = iy + 48 * K + (s == "eating" && !anim ? sin(t / 80.0) * 1.5 : 0);    // chewing
  if (anim == 'H') {  // green glow rings behind the eyes layer
    for (int i = 0; i < 3; i++) {
      float q = fmodf(p * 2 + i / 3.0, 1);
      spr.drawCircle(ix + 50 * K, iy + 50 * K, 30 + q * 50, q < 0.5 ? TFT_GREEN : 0x03E0);
    }
  }
  drawEye(ix + 43 * K, ey, eyes, anim ? 1 : sy);
  drawEye(ix + 57 * K, ey, eyes, anim ? 1 : sy);
  float mx = ix + 50 * K, my = iy + 62 * K;  // mouth area

  if (anim == 'F') {  // apple flies in, gets eaten in 3 bites, then a heart
    if (p < 0.35) {
      float q = p / 0.35, fx = 150 + (mx - 150) * q, fy = 10 + (my - 10) * q - sin(q * PI) * 30;
      spr.fillCircle(fx, fy, 11, TFT_RED); spr.drawWideLine(fx, fy - 11, fx + 2, fy - 17, 2, 0x8200);
      spr.fillEllipse(fx + 5, fy - 15, 4, 2, TFT_GREEN);
    } else if (p < 0.85) {
      int bites = (p - 0.35) / 0.5 * 3;
      spr.fillCircle(mx, my, 11 - bites * 3, TFT_RED);
      spr.fillCircle(mx + 9 - bites * 3, my - 4, 5, TFT_BLACK);  // bite mark
      for (int i = 0; i < 5; i++) spr.fillCircle(mx - 18 + (t / 7 + i * 37) % 36, my + 10 + (t / 5 + i * 13) % 14, 1, TFT_ORANGE);  // crumbs
      spr.setTextColor(TFT_WHITE); spr.drawString((t / 250) % 2 ? "nom" : "NOM", 112, 30, 2);
    } else {
      heart(mx, iy + 10 - (p - 0.85) * 120, 8, TFT_PINK);
      spr.setTextColor(TFT_YELLOW); spr.drawString("Yum!", 110, 30, 4);
    }
  }
  if (anim == 'P') {  // headbutts a ball 3 times, stars on each hit, confetti
    float c = fabsf(cos(p * 3 * PI));                    // 0 when berry is at the top of its jump
    float bx = ix + 50 * K + sin(p * 3 * PI) * 25, by = iy + 8 - 12 - c * 55;
    spr.fillCircle(bx, by, 11, TFT_WHITE);
    spr.fillCircle(bx, by, 4, TFT_RED); spr.drawCircle(bx, by, 11, TFT_RED);  // beach-ball dot
    if (c < 0.25) { star(bx - 18, by + 8, 7, TFT_YELLOW); star(bx + 18, by + 8, 7, TFT_YELLOW); }
    const uint16_t conf[] = {TFT_YELLOW, TFT_CYAN, TFT_MAGENTA, TFT_GREEN, TFT_ORANGE};
    for (int i = 0; i < 14; i++) {
      float q = fmodf(p * 1.3 + i * 0.071, 1);
      spr.fillRect((i * 37 + (int)(sin(t / 150.0 + i) * 8)) % SPR_W, q * SPR_H, 3, 3, conf[i % 5]);
    }
    if (p > 0.75) { spr.setTextColor(TFT_YELLOW); spr.drawString("Wheee!", 95, 4, 4); }
  }
  if (anim == 'T') {  // too tired to play
    spr.setTextColor(TFT_ORANGE); spr.drawString("Too tired...", 60, 4, 2);
    spr.setTextColor(TFT_CYAN); spr.drawString("Sleep first", 66, 20, 2);
    spr.fillCircle(ix + 64 * K, iy + 40 * K + p * 30, 3, TFT_SKYBLUE);  // sweat drop
  }
  if (anim == 'C') {  // soap bubbles rising, then sparkles
    if (p < 0.8) for (int i = 0; i < 12; i++) {
      float q = fmodf(p * 1.6 + i * 0.083, 1);
      int bx = 15 + (i * 53) % 135 + sin((t / 200.0) + i) * 6, by = 165 - q * 165, r = 4 + i % 4 * 2;
      spr.drawCircle(bx, by, r, TFT_SKYBLUE);
      spr.drawPixel(bx - r / 2, by - r / 2, TFT_WHITE);
    }
    if (p > 0.6) for (int i = 0; i < 5; i++) {
      int r = 3 + (int)((t / 60 + i * 2) % 6);
      star(ix + (i * 47) % 160, iy + 20 + (i * 61) % 120, r, TFT_WHITE);
    }
    if (p > 0.75) { spr.setTextColor(TFT_CYAN); spr.drawString("Fresh!", 100, 4, 4); }
  }
  if (anim == 'H') {  // green crosses float up
    for (int i = 0; i < 6; i++) {
      float q = fmodf(p * 1.5 + i / 6.0, 1);
      plus(15 + i * 27, 160 - q * 150, 5 + (i % 2) * 2, q < 0.7 ? TFT_GREEN : 0x03E0);
    }
    if (p > 0.6) { spr.setTextColor(TFT_GREEN); spr.drawString("Healed!", 85, 4, 4); }
  }

  if (s == "sleeping") {  // floating Z
    int z = (t / 40) % 60;
    spr.setTextColor(TFT_CYAN);
    spr.drawString("z", 120 + z / 4, 40 - z / 2, 4);
  }
  if (s == "sick") { spr.setTextColor(TFT_GREENYELLOW); spr.drawString("sick", 4, 4, 2); }
  spr.pushSprite(SPR_X, SPR_Y);
}

void drawScreen() {
  tft.fillRect(0, 0, SCR_W, 20, TFT_NAVY);
  tft.setTextColor(TFT_WHITE, TFT_NAVY);
  tft.drawString(pet.state + "  age " + String(pet.age / 60) + "h", 4, 2, 2);
  tft.drawRightString(WiFi.localIP().toString(), SCR_W - 4, 2, 2);
  drawBar(198, "Hunger", pet.hunger, TFT_ORANGE);
  drawBar(214, "Happy", pet.happiness, TFT_MAGENTA);
  drawBar(230, "Health", pet.health, TFT_GREEN);
  drawBar(246, "Energy", pet.energy, TFT_CYAN);
  drawBar(262, "Clean", pet.cleanliness, TFT_BLUE);
  int w = SCR_W / BTN_COUNT;
  for (int i = 0; i < BTN_COUNT; i++) {
    tft.fillRoundRect(i * w + 2, BTN_Y, w - 4, BTN_H - 2, 6, TFT_DARKCYAN);
    tft.setTextColor(TFT_WHITE, TFT_DARKCYAN);
    tft.drawCentreString(btnNames[i], i * w + w / 2, BTN_Y + 13, 2);
  }
}

void displayLoop() {
  // Redraw only when something changed, to avoid flicker.
  String now = pet.state + pet.hunger + "," + pet.happiness + "," + pet.health + "," + pet.energy + "," + pet.cleanliness + "," + pet.age / 60;
  if (now != lastDrawn) { lastDrawn = now; detectAction(); drawScreen(); }
  if (millis() - lastFrame >= 40) { lastFrame = millis(); drawPet(lastFrame); }  // ~25 fps

  if (ts.tirqTouched() && ts.touched() && millis() - lastTouch > 400) {
    TS_Point p = ts.getPoint();
    // shortcut: standard CYD raw range; adjust if taps land on the wrong button.
    int lx = map(p.x, 200, 3700, 0, 320), ly = map(p.y, 240, 3800, 0, 240);  // landscape (touch rotation 1)
    int x = 239 - ly, y = lx;  // -> portrait (screen rotation 0)
    if (y >= BTN_Y) {
      lastTouch = millis();
      int b = constrain(x / (SCR_W / BTN_COUNT), 0, BTN_COUNT - 1);
      if (!pet.isAlive) handleReset();                              // tap a dead pet to start a new one
      else if (b == 1 && pet.energy < 10) startAnim('T');           // same rule as handlePlay()
      else btnActions[b]();  // web reply goes nowhere, harmless
    }
  }
}
