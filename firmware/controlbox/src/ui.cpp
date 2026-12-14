#include "ui.h"
#include <TFT_eSPI.h>
#include <Preferences.h>
#include <time.h>
#include "radio.h"
#if __has_include("qrcode.h")
#include "qrcode.h"          // ESP-IDF's QR encoder (esp_qrcode_*), part of the Arduino core
#define HAVE_QR 1
#endif

static TFT_eSPI tft;
static TFT_eSprite spr(&tft);
static bool useSprite = false;
static TFT_eSPI *g = &tft;     // draw target: the sprite when it fits in memory

// ---- Palette: monocrystalline cell blue, busbar silver, sunlight amber ----
static uint16_t C_BG, C_CELL, C_GRID, C_INK, C_MUTED, C_SUN;
static uint16_t C_OK, C_DUST, C_SHADE, C_CLOUD, C_WIRE, C_REF, C_UNSURE, C_DARK;

static Screen screen = SCR_VERDICT;
static bool confirmOpen = false;
static uint32_t confirmAt = 0;
static char toast[48] = "";
static uint32_t toastUntil = 0;
static uint32_t lastDraw = 0;
static bool dirty = true;
#ifdef TOUCH_CS
static uint32_t lastTouch = 0;
#endif
// Claim code for the web console (Setup → Add to web)
static NxClaimPacket claimPkt;
static bool claimOpen = false;
static uint32_t claimAt = 0, claimAskedAt = 0;

static const int W = 320, H = 240;
static const int BTN_Y = 198, BTN_H = 38;

static void palette() {
  C_BG = tft.color565(10, 20, 48);     C_CELL = tft.color565(19, 36, 80);
  C_GRID = tft.color565(36, 58, 112);  C_INK = tft.color565(236, 240, 248);
  C_MUTED = tft.color565(140, 156, 192); C_SUN = tft.color565(246, 186, 48);
  C_OK = tft.color565(64, 196, 146);   C_DUST = tft.color565(214, 168, 76);
  C_SHADE = tft.color565(156, 140, 222); C_CLOUD = tft.color565(150, 172, 198);
  C_WIRE = tft.color565(236, 84, 62);  C_REF = tft.color565(242, 142, 64);
  C_UNSURE = tft.color565(172, 174, 190); C_DARK = tft.color565(98, 116, 160);
}

struct VerdictLook { const char *title; uint16_t color; };
static VerdictLook look(uint8_t v) {
  switch (v) {
    case NX_V_HEALTHY: return {"All good", C_OK};
    case NX_V_LOW_LIGHT: return {"Resting", C_DARK};
    case NX_V_CLOUD: return {"Cloudy", C_CLOUD};
    case NX_V_DUST: return {"Dusty panels", C_DUST};
    case NX_V_SHADE: return {"New shadow", C_SHADE};
    case NX_V_WIRING: return {"Wiring fault", C_WIRE};
    case NX_V_REF_FAULT: return {"Sensor dirty", C_REF};
    case NX_V_UNCERTAIN: return {"Not sure yet", C_UNSURE};
    case NX_V_WATCHING: return {"Watching", C_UNSURE};
    default: return {"Starting", C_DARK};
  }
}

static String hhmm(uint32_t epoch) {
  if (!epoch) return "--:--";
  time_t t = epoch; struct tm tmv; localtime_r(&t, &tmv);
  char b[8]; snprintf(b, sizeof(b), "%02d:%02d", tmv.tm_hour, tmv.tm_min);
  return b;
}

static String actionLine(const NxStatusPacket &s) {
  switch (s.action) {
    case NX_A_CLEAN_SCHEDULED: return s.nextCleanEpoch ? "Robot cleans at " + hhmm(s.nextCleanEpoch) : String("Robot cleans at dusk");
    case NX_A_CLEANING: return "Robot is cleaning now";
    case NX_A_CHECK_SHADE: return "Check for something shading the panel";
    case NX_A_CALL_INSTALLER: return "Call your installer: check connectors";
    case NX_A_CLEAN_REF_CELL: return "Wipe the reference cell";
    case NX_A_VERIFYING: return "Checking the clean brought output back";
    default: break;
  }
  switch (s.verdict) {
    case NX_V_HEALTHY: return "Nothing to do";
    case NX_V_CLOUD: return "Clouds pass. Nothing to do";
    case NX_V_LOW_LIGHT: return "Too dark to judge the panel";
    case NX_V_WATCHING: return "Output is low. Waiting 10 min";
    case NX_V_UNCERTAIN: return "Sensors disagree. Logging only";
    default: return "";
  }
}

// Busbar texture: faint vertical lines, the look of a PV cell.
static void cellTexture(int x, int y, int w, int h) {
  g->fillRect(x, y, w, h, C_CELL);
  for (int k = x + 12; k < x + w; k += 26) g->drawFastVLine(k, y, h, C_GRID);
}

static void header(const NxStatusPacket &s, uint32_t age) {
  g->fillRect(0, 0, W, 24, C_BG);
  g->setTextFont(2); g->setTextDatum(ML_DATUM); g->setTextColor(C_MUTED, C_BG);
  static const char *names[] = {"Verdict", "Evidence", "Robot", "Setup"};
  g->drawString(names[screen], 10, 12);
  for (int k = 0; k < SCR_COUNT; k++)
    g->fillCircle(78 + k * 10, 12, 3, k == screen ? C_INK : C_GRID);
  bool live = age < 8000;
  g->setTextDatum(MR_DATUM);
  g->setTextColor(live ? C_INK : C_WIRE, C_BG);
  g->drawString(live ? hhmm(s.epoch) : String("dock offline"), W - 10, 12);
  g->fillCircle(W - (live ? 52 : 96), 12, 4, live ? C_OK : C_WIRE);
}

static int wrap(const String &text, int x, int y, int w, uint16_t color);

// ---- Setup: pair with the dock, then add the dock to the web console ----
static bool setupActive() { return screen == SCR_SETUP || !radioPaired(); }

static const char *setupButton(bool &primary) {
  primary = true;
  if (!radioPaired()) {
    PairState ps = radioPairState();
    if (ps == PAIR_HELLO || ps == PAIR_CONFIRM) { primary = false; return "Pairing"; }
    primary = radioBeaconAgeMs() < 8000 && radioBeacon().pairOpen;
    return "Pair";
  }
  NxStatusPacket s = radioStatus();
  if (radioHaveStatus() && s.claimed) { primary = false; return "Show code"; }
  return "Add to web";
}

static void drawSetup() {
  g->setTextDatum(TL_DATUM);
  g->setTextFont(4); g->setTextColor(C_INK);
  char b[64];
  if (!radioPaired()) {
    PairState ps = radioPairState();
    bool heard = radioBeaconAgeMs() < 8000;
    NxBeaconPacket bc = radioBeacon();
    g->drawString(ps == PAIR_OK ? "Paired" : "Pair with the dock", 14, 34);
    g->setTextFont(2); g->setTextColor(C_MUTED);
    int y = 70;
    if (!heard) {
      snprintf(b, sizeof(b), "Looking for a dock (channel %u)...", radioChannel());
      y = wrap(b, 14, y, W - 28, C_MUTED);
      y = wrap("Power the dock on. This box finds it on its own.", 14, y + 4, W - 28, C_MUTED);
    } else {
      snprintf(b, sizeof(b), "Found %s", bc.deviceId);
      g->setTextColor(C_INK); g->drawString(b, 14, y); y += 22;
      y = wrap(bc.pairOpen ? "Pairing is open. Press Pair (button 1)." :
                             "Pairing is closed. Switch the dock off and on, then press Pair within 3 minutes.",
               14, y, W - 28, bc.pairOpen ? C_OK : C_SUN);
    }
    if (ps == PAIR_HELLO || ps == PAIR_CONFIRM) wrap("Agreeing on a secret key with the dock...", 14, y + 8, W - 28, C_SUN);
    if (ps == PAIR_FAILED) wrap(String("Did not pair: ") + radioPairError(), 14, y + 8, W - 28, C_WIRE);
    return;
  }
  NxStatusPacket s = radioStatus();
  g->drawString("Setup", 14, 34);
  g->setTextFont(2); g->setTextColor(C_MUTED);
  g->drawString("Paired with the dock. Check code:", 14, 70);
  snprintf(b, sizeof(b), "%04u", radioCheckCode());
  g->setFreeFont(&FreeSansBold18pt7b); g->setTextColor(C_SUN);
  g->drawString(b, 14, 90);
  g->setTextFont(2);
  wrap("The web console shows the same 4 digits for this box. If they differ, unpair.", 14, 130, W - 28, C_MUTED);
  bool live = radioStatusAgeMs() < 8000;
  g->setTextColor(live && s.claimed ? C_OK : C_MUTED);
  g->drawString(!live ? "Dock offline" : s.claimed ? "Added to the web console" : "Not in the web console yet", 14, 172);
}

#ifdef HAVE_QR
static int qrX = 0, qrY = 0, qrScale = 3;
static void drawQr(esp_qrcode_handle_t q) {
  int n = esp_qrcode_get_size(q);
  int scale = max(1, min(qrScale, 150 / (n + 2)));
  int side = (n + 2) * scale;
  g->fillRect(qrX, qrY, side, side, TFT_WHITE);       // quiet zone, black on white for scanners
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++)
      if (esp_qrcode_get_module(q, x, y)) g->fillRect(qrX + (x + 1) * scale, qrY + (y + 1) * scale, scale, scale, TFT_BLACK);
}
#endif

static void drawClaim() {
  g->fillRect(0, 24, W, BTN_Y - 26, C_BG);
  g->setTextDatum(TL_DATUM);
  g->setTextFont(2); g->setTextColor(C_MUTED);
  g->drawString("Add this dock in the web console", 12, 30);
  g->setFreeFont(&FreeSansBold18pt7b); g->setTextColor(C_SUN);
  g->drawString(claimPkt.code, 12, 56);
  uint32_t left = claimPkt.expiresS > (millis() - claimAt) / 1000 ? claimPkt.expiresS - (millis() - claimAt) / 1000 : 0;
  char b[48];
  snprintf(b, sizeof(b), left ? "Valid for %lu min" : "Expired: ask again", (unsigned long)(left + 59) / 60);
  g->setTextFont(2); g->setTextColor(left ? C_MUTED : C_WIRE);
  g->drawString(b, 12, 100);
  wrap("Scan the code, or type it in Console > Add device.", 12, 124, 150, C_MUTED);
#ifdef HAVE_QR
  qrX = 172; qrY = 34;
  esp_qrcode_config_t cfg = {};
  cfg.display_func = drawQr;
  cfg.max_qrcode_version = 10;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  esp_qrcode_generate(&cfg, claimPkt.url);
#endif
}

static void button(int x, int w, const char *label, bool primary) {
  uint16_t bg = primary ? C_SUN : C_CELL;
  g->fillRoundRect(x, BTN_Y, w, BTN_H, 6, bg);
  if (!primary) g->drawRoundRect(x, BTN_Y, w, BTN_H, 6, C_GRID);
  g->setTextFont(4); g->setTextDatum(MC_DATUM);
  g->setTextColor(primary ? C_BG : C_INK, bg);
  g->drawString(label, x + w / 2, BTN_Y + BTN_H / 2 + 1);
}

// Wrap text in font 2 inside width w; returns the y after the last line.
static int wrap(const String &text, int x, int y, int w, uint16_t color) {
  g->setTextFont(2); g->setTextDatum(TL_DATUM); g->setTextColor(color);
  String line, word;
  for (unsigned k = 0; k <= text.length(); k++) {
    char c = k < text.length() ? text[k] : ' ';
    if (c == ' ') {
      String t = line.length() ? line + " " + word : word;
      if (g->textWidth(t) > w && line.length()) { g->drawString(line, x, y); y += 17; line = word; }
      else line = t;
      word = "";
    } else word += c;
  }
  if (line.length()) { g->drawString(line, x, y); y += 17; }
  return y;
}

static void drawVerdict(const NxStatusPacket &s) {
  VerdictLook v = look(s.verdict);
  g->fillRect(0, 24, 6, BTN_Y - 30, v.color);
  g->setFreeFont(&FreeSansBold18pt7b);
  g->setTextDatum(TL_DATUM); g->setTextColor(v.color);
  g->drawString(v.title, 18, 34);
  g->setTextFont(4); g->setTextColor(C_INK);
  g->drawString(actionLine(s), 18, 76);

  // Output against expected: the gap is the story.
  int bx = 18, by = 124, bw = 284, bh = 22;
  float exp = s.expectedP > 0.1f ? s.expectedP : 0;
  float frac = exp > 0 ? constrain(s.panelP / exp, 0.0f, 1.2f) : 0;
  g->drawRect(bx, by, bw, bh, C_GRID);
  int fw = (int)(min(frac, 1.0f) * (bw - 2));
  g->fillRect(bx + 1, by + 1, fw, bh - 2, C_SUN);
  if (frac < 1.0f && exp > 0) {   // the lost part, hatched in the verdict colour
    for (int k = bx + 1 + fw; k < bx + bw - 1; k += 4) g->drawFastVLine(k, by + 1, bh - 2, v.color);
  }
  g->setTextFont(2); g->setTextColor(C_MUTED);
  char b[64];
  if (exp > 0) snprintf(b, sizeof(b), "%.1f W now, %.1f W expected", s.panelP, exp);
  else snprintf(b, sizeof(b), "%.1f W now", s.panelP);
  g->drawString(b, bx, by + bh + 6);
  if (exp > 0 && s.lossPct >= 1) {
    snprintf(b, sizeof(b), "%.0f%% low", s.lossPct);
    g->setTextDatum(TR_DATUM); g->setTextColor(v.color);
    g->drawString(b, bx + bw, by + bh + 6);
  }
  if (s.confidence && s.verdict != NX_V_LOW_LIGHT) {
    g->setTextDatum(TR_DATUM); g->setTextColor(C_MUTED);
    snprintf(b, sizeof(b), "%u%% sure", s.confidence);
    g->drawString(b, bx + bw, 40);
  }
}

static void layerRow(int y, const char *name, const String &value, bool ok, uint16_t mark) {
  g->fillCircle(24, y + 9, 5, ok ? mark : C_GRID);
  g->setTextFont(2); g->setTextDatum(TL_DATUM); g->setTextColor(C_MUTED);
  g->drawString(name, 38, y + 1);
  g->setTextFont(4); g->setTextDatum(TR_DATUM); g->setTextColor(ok ? C_INK : C_MUTED);
  g->drawString(value, W - 14, y - 3);
  g->drawFastHLine(14, y + 24, W - 28, C_GRID);
}

static void drawLayers(const NxStatusPacket &s) {
  char b[40];
  snprintf(b, sizeof(b), "%.0f W/m2", s.gClean);
  layerRow(32, "Clean cell: true sunlight", b, s.layersOk & 1, C_SUN);
  if (!isnan(s.soilingRatio)) snprintf(b, sizeof(b), "%.0f%% of clean", s.soilingRatio * 100);
  else snprintf(b, sizeof(b), "%.0f W/m2", s.gTwin);
  layerRow(64, "Twin cell: sunlight through dust", b, s.layersOk & 2,
           (!isnan(s.soilingRatio) && s.soilingRatio < 0.95f) ? C_DUST : C_OK);
  if (!isnan(s.dustIndex)) snprintf(b, sizeof(b), "%+.0f%%", s.dustIndex); else snprintf(b, sizeof(b), "no baseline");
  layerRow(96, "Dust sensor on the glass", b, s.layersOk & 4,
           (!isnan(s.dustIndex) && s.dustIndex > 15) ? C_DUST : C_OK);
  layerRow(128, "Sky data (Open-Meteo)", (s.flags & NX_F_SKY_OK) ? String("online") : String("offline model"),
           true, (s.flags & NX_F_SKY_OK) ? C_OK : C_DARK);
  g->setTextFont(2); g->setTextDatum(TL_DATUM); g->setTextColor(C_MUTED);
  snprintf(b, sizeof(b), "Panel %.1f V  %.2f A", s.panelV, s.panelI);
  g->drawString(b, 14, 164);
  String t = "Panel " + (isnan(s.tPanel) ? String("--") : String(s.tPanel, 0)) + " C, air " +
             (isnan(s.tAir) ? String("--") : String(s.tAir, 0)) + " C";
  g->setTextDatum(TR_DATUM);
  g->drawString(t, W - 14, 164);
}

static const char *robotWords(uint8_t r) {
  switch (r) {
    case NX_R_DOCKED: return "Parked at the dock";
    case NX_R_HOMING: return "Returning to the dock";
    case NX_R_DRY_OUT: case NX_R_DRY_BACK: return "Dry brushing";
    case NX_R_CHECKING: return "Checking the dust";
    case NX_R_MIST_OUT: return "Misting and brushing";
    case NX_R_MIST_BACK: return "Brushing after spray";
    case NX_R_ABORTING: return "Stopping, going home";
    default: return "Stopped: needs a check";
  }
}

static void drawRobot(const NxStatusPacket &s) {
  // The rail, drawn as a panel row seen from above.
  int x0 = 30, x1 = 290, y = 70;
  cellTexture(x0, y - 22, x1 - x0, 44);
  g->drawFastHLine(x0 - 10, y - 24, x1 - x0 + 20, C_MUTED);
  g->drawFastHLine(x0 - 10, y + 24, x1 - x0 + 20, C_MUTED);
  g->fillRect(x0 - 22, y - 28, 14, 56, C_GRID);           // dock
  uint8_t r = s.robotState;
  int cx; int dir = 0;
  switch (r) {
    case NX_R_DRY_OUT: case NX_R_MIST_OUT: cx = (x0 + x1) / 2; dir = 1; break;
    case NX_R_DRY_BACK: case NX_R_MIST_BACK: case NX_R_HOMING: case NX_R_ABORTING: cx = (x0 + x1) / 2; dir = -1; break;
    default: cx = x0 + 6;
  }
  uint16_t cc = r == NX_R_FAULT ? C_WIRE : C_SUN;
  g->fillRect(cx - 6, y - 30, 12, 60, cc);
  if (dir) {
    int ax = cx + dir * 18;
    g->fillTriangle(ax, y, ax - dir * 10, y - 8, ax - dir * 10, y + 8, C_INK);
  }
  if (r == NX_R_MIST_OUT)
    for (int k = 0; k < 5; k++) g->fillCircle(cx + 14 + k * 7, y - 16 + (k % 2) * 30, 2, C_CLOUD);

  g->setTextFont(4); g->setTextDatum(TL_DATUM); g->setTextColor(r == NX_R_FAULT ? C_WIRE : C_INK);
  g->drawString(robotWords(r), 14, 112);
  g->setTextFont(2); g->setTextColor(C_MUTED);
  String next = s.nextCleanEpoch ? "Next clean " + hhmm(s.nextCleanEpoch) : String("No clean planned");
  g->drawString(next, 14, 144);
  if (s.lastSweepEpoch) {
    char b[48]; snprintf(b, sizeof(b), "Last I-V sweep %s: %.1f W max", hhmm(s.lastSweepEpoch).c_str(), s.lastPmax);
    g->drawString(b, 14, 164);
  }
}

static void drawConfirm() {
  g->fillRoundRect(20, 40, W - 40, 150, 8, C_CELL);
  g->drawRoundRect(20, 40, W - 40, 150, 8, C_SUN);
  g->setTextFont(4); g->setTextDatum(TC_DATUM); g->setTextColor(C_INK);
  g->drawString("Start cleaning now?", W / 2, 62);
  g->setTextFont(2); g->setTextColor(C_MUTED);
  g->drawString("Dry brush first, mist only if dust sticks.", W / 2, 98);
  g->drawString("Press Clean now again to start.", W / 2, 118);
  g->drawString("Press Screen to cancel.", W / 2, 138);
}

static void render() {
  NxStatusPacket s = radioStatus();
  uint32_t age = radioStatusAgeMs();
  g->fillRect(0, 0, W, H, C_BG);
  header(s, age);
  if (claimOpen) drawClaim();
  else if (setupActive()) drawSetup();
  else if (!radioHaveStatus()) {
    g->setTextFont(4); g->setTextDatum(MC_DATUM); g->setTextColor(C_INK);
    g->drawString("Looking for the dock", W / 2, 96);
    g->setTextFont(2); g->setTextColor(C_MUTED);
    char b[40]; snprintf(b, sizeof(b), "Listening on channel %u", radioChannel());
    g->drawString(b, W / 2, 126);
  } else if (screen == SCR_VERDICT) drawVerdict(s);
  else if (screen == SCR_LAYERS) drawLayers(s);
  else drawRobot(s);

  if (claimOpen) {
    button(14, 140, "Close", false);
    button(166, 140, "Next", false);
  } else if (setupActive()) {
    bool primary;
    const char *label = setupButton(primary);
    button(14, 140, label, primary);
    button(166, 140, "Next", false);
  } else if (confirmOpen) {
    drawConfirm();
    button(14, 140, "Start", true);     // under Button 1 "Clean now"
    button(166, 140, "Cancel", false);  // under Button 2 "Screen"
  } else {
    bool cleaning = s.robotState != NX_R_DOCKED && s.robotState != NX_R_FAULT;
    button(14, 140, cleaning ? "Stop" : "Clean now", !cleaning);
    button(166, 140, "Next", false);
  }
  if (millis() < toastUntil) {
    g->fillRoundRect(30, BTN_Y - 34, W - 60, 28, 6, C_INK);
    g->setTextFont(2); g->setTextDatum(MC_DATUM); g->setTextColor(C_BG, C_INK);
    g->drawString(toast, W / 2, BTN_Y - 20);
  }
  if (useSprite) spr.pushSprite(0, 0);
}

static void showToast(const char *t) {
  strncpy(toast, t, sizeof(toast) - 1); toast[sizeof(toast) - 1] = 0;
  toastUntil = millis() + 4000; dirty = true;
}

static void startClean() {
  confirmOpen = false;
  showToast(radioSend(NX_CMD_CLEAN_NOW) ? "Sent. Waiting for the dock..." : "Dock not found");
}

void uiNextScreen() { claimOpen = false; screen = (Screen)((screen + 1) % SCR_COUNT); dirty = true; }

// The left button on the Setup screen.
static void setupAction() {
  if (!radioPaired()) {
    PairState ps = radioPairState();
    if (ps != PAIR_HELLO && ps != PAIR_CONFIRM) radioStartPairing();
  } else if (radioSend(NX_CMD_GET_CLAIM)) {
    claimAskedAt = millis();
    showToast("Asking the cloud for a code...");
  } else showToast("Dock not in range");
  dirty = true;
}

void uiCleanButton() {
  if (claimOpen) { claimOpen = false; dirty = true; return; }
  if (setupActive()) { setupAction(); return; }
  NxStatusPacket s = radioStatus();
  bool cleaning = radioHaveStatus() && s.robotState != NX_R_DOCKED && s.robotState != NX_R_FAULT;
  if (confirmOpen) startClean();
  else if (cleaning) { radioSend(NX_CMD_ABORT); showToast("Stopping the robot"); }
  else { confirmOpen = true; confirmAt = millis(); }
  dirty = true;
}

void uiModeButton() {
  if (claimOpen) claimOpen = false;
  else if (confirmOpen) confirmOpen = false;
  else uiNextScreen();
  dirty = true;
}

#ifdef TOUCH_CS
static void touchCalibrate(bool force) {
  Preferences p;
  uint16_t cal[5];
  p.begin("touch", false);
  bool have = p.getBytesLength("cal") == sizeof(cal);
  if (have && !force) {
    p.getBytes("cal", cal, sizeof(cal));
    tft.setTouch(cal);
  } else {
    tft.fillScreen(C_BG);
    tft.setTextFont(4); tft.setTextDatum(MC_DATUM); tft.setTextColor(C_INK, C_BG);
    tft.drawString("Touch the corners", W / 2, H / 2 - 14);
    tft.setTextFont(2); tft.setTextColor(C_MUTED, C_BG);
    tft.drawString("as each arrow appears", W / 2, H / 2 + 14);
    tft.calibrateTouch(cal, C_SUN, C_BG, 15);
    p.putBytes("cal", cal, sizeof(cal));
  }
  p.end();
}
#endif

void uiBegin(bool forceTouchCal) {
  tft.init();
  tft.setRotation(1);           // landscape 320 × 240
  palette();
  tft.fillScreen(C_BG);
#ifdef TOUCH_CS
  touchCalibrate(forceTouchCal);
#else
  (void)forceTouchCal;           // no touch chip wired: the two buttons drive the UI
#endif
  spr.setColorDepth(8);
  useSprite = spr.createSprite(W, H) != nullptr;
  g = useSprite ? (TFT_eSPI *)&spr : &tft;
  if (!useSprite) Serial.println("[ui] not enough memory for a frame buffer: drawing directly");
  dirty = true;
}

#ifdef TOUCH_CS
static bool inRect(uint16_t x, uint16_t y, int rx, int ry, int rw, int rh) {
  return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}
#endif

void uiTick() {
  uint32_t now = millis();
#ifdef TOUCH_CS
  // The on-screen buttons sit above the physical ones: a tap does what the press does.
  uint16_t tx, ty;
  if (now - lastTouch > 250 && tft.getTouch(&tx, &ty)) {
    lastTouch = now;
    if (inRect(tx, ty, 14, BTN_Y, 140, BTN_H)) uiCleanButton();   // Clean now / Start / Pair / Close
    else if (inRect(tx, ty, 166, BTN_Y, 140, BTN_H)) uiModeButton();
    else if (!confirmOpen) uiNextScreen();
    dirty = true;
  }
#endif
  if (confirmOpen && now - confirmAt > 15000) { confirmOpen = false; dirty = true; }

  NxAckPacket a;
  if (radioTakeAck(a)) showToast(a.reason[0] ? a.reason : (a.accepted ? "Done" : "Refused"));
  NxClaimPacket c;
  if (radioTakeClaim(c)) {
    if (c.ok) { claimPkt = c; claimOpen = true; claimAt = now; toastUntil = 0; }
    else showToast(c.message[0] ? c.message : "No code: try again");
    dirty = true;
  }
  if (claimAskedAt && now - claimAskedAt > 12000 && !claimOpen) { claimAskedAt = 0; }
  if (claimOpen && now - claimAt > (uint32_t)claimPkt.expiresS * 1000UL) { claimOpen = false; dirty = true; }
  static PairState lastPs = PAIR_IDLE;
  if (radioPairState() != lastPs) {
    lastPs = radioPairState(); dirty = true;
    if (lastPs == PAIR_OK) { screen = SCR_SETUP; showToast("Paired with the dock"); }
  }
  if (toastUntil && now > toastUntil) { toastUntil = 0; dirty = true; }

  // Status arrives every 2 s; redraw at most 4 times a second.
  if ((dirty || now - lastDraw > 1000) && now - lastDraw > 250) {
    lastDraw = now; dirty = false;
    render();
  }
}
