/*
 * oled_mp3_player_v7.ino —— 简易音乐播放器（按老师演示视频行为）
 * FORGE ｜ 2026-10-12（Asia/Shanghai）｜基于 codex-mp3-v6
 * 【验证等级】已编写 + 已云端编译（esp8266 core 3.1.2）；未上板；未在 core 2.7.3 实际编译（只用通用 API）。
 *
 * 主页面（单页，三行）：
 *   行1：当前钢琴家  肖邦 / 贝多芬 / 李斯特
 *   行2：N 曲名   夜曲 / 致爱丽丝 / 爱之梦 // [CODEX审查修改] 保留完整曲名
 *   行3：D0下一首 D3播放
 * KEY1(D0)：切下一首并立刻播放，3→1 回绕。KEY2(D3)：从头重播当前曲目。
 * 播放画面：先「正在播声音N」(PLAY_TEXT_MS)，再柱状动画 + 底行「正在播声音N」，PLAY_SHOW_MS 后自动回主页面。
 * 只用 A1..A3 = D5/D6/D7。D8/A4 程序完全不碰（不 pinMode、不写），继电器也不动。
 */
#include <U8g2lib.h>
#include "u8g2_font_xifont_local.h"

#define TRACK_TOTAL     3
#define PULSE_MS        500   /* 触发拉低时长；无声可实测 1000 */
#define TRIG_IDLE_HIGHZ 1     /* 1=A 脚空闲高阻 INPUT（推荐）；0=空闲推挽 HIGH */
#define MP3_BOOT_MS     1000  /* 上电后此时间内忽略播放（模块读卡） */
#define TRIG_GAP_MS     100   /* 两次触发之间至少释放 100ms */
#define PLAY_TEXT_MS    600   /* 先只显示文字的时长 */
#define PLAY_SHOW_MS    9800  /* 播放画面总时长，之后自动回主页面（<10s） */
#define VIZ_FRAME_MS    80
#define DEBOUNCE_MS     50
/* 字体 16x16，基线上方 14px、下方 1px → 三行基线 15/36/57，最低像素行 58 < 64 */
#define Y_L1            15
#define Y_L2            36
#define Y_L3            57

/* KEY1：默认 D0（GPIO16，无内部上拉 → 必须外接 10k 到 3.3V）。
 * KEY1_USE_D4=1：把 KEY1 线实际改接到 D4（GPIO2，内部上拉；上电勿按住）。只改宏不改线无效。 */
#define KEY1_USE_D4 0
#if KEY1_USE_D4
#define PIN_KEY_NEXT D4
#else
#define PIN_KEY_NEXT D0
#endif
#define PIN_KEY_PLAY D3   /* GPIO0，启动脚：上电/复位勿按住 */

#define PIN_MP3_A1 D5   /* GPIO14 直连 */
#define PIN_MP3_A2 D6   /* GPIO12 经 J1（插「语音」侧） */
#define PIN_MP3_A3 D7   /* GPIO13 经 J2（插「语音」侧） */

U8G2_SH1106_128X64_NONAME_1_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);

static const char* const PIANIST[TRACK_TOTAL] = {"肖邦", "贝多芬", "李斯特"};
static const char* const TITLE[TRACK_TOTAL]   = {"夜曲", "致爱丽丝", "爱之梦"}; // [CODEX审查修改] 完整曲名

static uint8_t track = 1;
static bool playing = false;
static uint32_t playStartMs = 0, lastFrameMs = 0;
static uint32_t pulseEndMs = 0;
static int8_t pulsePin = -1;
static bool mp3Ready = false;
static bool bootKey2Held = false;      /* 开机时 KEY2 已按住 → 等松开前不算 */
static uint32_t triggerReleasedMs = 0;

struct Key { uint8_t pin; int stable; int lastRaw; uint32_t changeMs; };
static Key k1 = {PIN_KEY_NEXT, HIGH, HIGH, 0};
static Key k2 = {PIN_KEY_PLAY, HIGH, HIGH, 0};

static bool fallingEdge(Key &k){
  int raw = digitalRead(k.pin);
  uint32_t now = millis();
  if (raw != k.lastRaw) { k.lastRaw = raw; k.changeMs = now; }
  if ((uint32_t)(now - k.changeMs) >= DEBOUNCE_MS && raw != k.stable) {
    k.stable = raw;
    Serial.print(F("[KEYRAW] gpio=")); Serial.print(k.pin);
    Serial.print(F(" level=")); Serial.println(raw);
    return raw == LOW;
  }
  return false;
}

static int trackPin(uint8_t t){
  if (t == 2) return PIN_MP3_A2;
  if (t == 3) return PIN_MP3_A3;
  return PIN_MP3_A1;
}
static const char* pinName(int p){
  if (p == PIN_MP3_A2) return "A2/D6";
  if (p == PIN_MP3_A3) return "A3/D7";
  return "A1/D5";
}
static void idlePin(int p){
#if TRIG_IDLE_HIGHZ
  pinMode(p, INPUT);
#else
  digitalWrite(p, HIGH); pinMode(p, OUTPUT);
#endif
}
static void releaseAllTracks(){
  idlePin(PIN_MP3_A1); idlePin(PIN_MP3_A2); idlePin(PIN_MP3_A3);
  pulsePin = -1; pulseEndMs = 0;
  triggerReleasedMs = millis();
}
static void startTriggerPulse(uint8_t t){
  releaseAllTracks();
  int p = trackPin(t);
  digitalWrite(p, LOW); pinMode(p, OUTPUT);
  pulsePin = (int8_t)p;
  pulseEndMs = millis() + (uint32_t)PULSE_MS; if (pulseEndMs == 0) pulseEndMs = 1;
  Serial.print(F("[TRIG] ")); Serial.print(pinName(p)); Serial.print(F(" LOW for "));
  Serial.print(PULSE_MS); Serial.print(F("ms, read=")); Serial.println(digitalRead(p));
}
static void servicePulse(){
  if (pulseEndMs == 0) return;
  if ((int32_t)(millis() - pulseEndMs) >= 0) {
    if (pulsePin >= 0) {
      idlePin(pulsePin);
      Serial.print(F("[TRIG] ")); Serial.print(pinName(pulsePin));
      Serial.print(F(" released, idle read=")); Serial.println(digitalRead(pulsePin));
    }
    pulsePin = -1; pulseEndMs = 0;
    triggerReleasedMs = millis();
  }
}

static void drawMain(){
  u8g2.setCursor(0, Y_L1); u8g2.print(PIANIST[track - 1]);
  u8g2.setCursor(0, Y_L2); u8g2.print(track); // [CODEX审查修改] 去掉冗余前缀，为完整曲名留空间
  u8g2.print(" "); u8g2.print(TITLE[track - 1]); // [CODEX审查修改] 最长四个汉字加编号、空格，可放进128px
  u8g2.setCursor(0, Y_L3); u8g2.print("D0下一首 D3播放"); /* 120px */
}
static void drawPlaying(bool bars){
  if (!bars) {
    u8g2.setCursor(0, 36); u8g2.print("正在播声音"); u8g2.print(track);
    return;
  }
  /* 柱状伪动画（非真实频谱）：y 4..40，底行文字基线 57 */
  const uint8_t n = 8, barW = 10, gap = 4, baseY = 40, maxH = 36;
  uint32_t t = millis();
  for (uint8_t i = 0; i < n; i++) {
    uint8_t h = (uint8_t)(6 + ((t / 37 + i * 17) * (i + 3)) % (maxH - 5));
    uint8_t x = (uint8_t)(4 + i * (barW + gap));
    u8g2.drawBox(x, (u8g2_uint_t)(baseY - h), barW, h);
  }
  u8g2.setCursor(0, Y_L3); u8g2.print("正在播声音"); u8g2.print(track);
}
static void render(){
  u8g2.setFont(u8g2_font_xifont_local);
  bool bars = playing && (uint32_t)(millis() - playStartMs) >= PLAY_TEXT_MS;
  u8g2.firstPage();
  do { if (playing) drawPlaying(bars); else drawMain(); } while (u8g2.nextPage());
}

/* 统一的播放入口：返回 false 表示本次被忽略 */
static bool tryPlay(const __FlashStringHelper* who){
  uint32_t now = millis();
  if (!mp3Ready) { Serial.print(who); Serial.println(F(" ignored (module boot wait)")); return false; }
  if (pulseEndMs != 0 || (uint32_t)(now - triggerReleasedMs) < TRIG_GAP_MS) {
    Serial.print(who); Serial.println(F(" ignored (pulse busy / release gap)")); return false;
  }
  playing = true; playStartMs = now; lastFrameMs = now;
  Serial.print(who); Serial.print(F(" play track=")); Serial.println(track);
  startTriggerPulse(track);
  render();
  return true;
}

void setup(){
  releaseAllTracks();               /* 只动 D5/D6/D7；D8 不碰 */
  Serial.begin(115200); delay(50); Serial.println();
  Serial.print(F("[oled_mp3 v7] tracks=")); Serial.print(TRACK_TOTAL);
  Serial.print(F(" PULSE_MS=")); Serial.print(PULSE_MS);
  Serial.print(F(" TRIG_IDLE_HIGHZ=")); Serial.println(TRIG_IDLE_HIGHZ);
#if KEY1_USE_D4
  pinMode(PIN_KEY_NEXT, INPUT_PULLUP);
#else
  pinMode(PIN_KEY_NEXT, INPUT);     /* D0 外接 10k 到 3.3V */
#endif
  pinMode(PIN_KEY_PLAY, INPUT_PULLUP);
  k1.stable = k1.lastRaw = digitalRead(PIN_KEY_NEXT);
  k2.stable = k2.lastRaw = digitalRead(PIN_KEY_PLAY);
  k1.changeMs = k2.changeMs = millis();
  bootKey2Held = (k2.stable == LOW);
  Serial.print(F("[BOOT] KEY1 gpio=")); Serial.print(PIN_KEY_NEXT);
  Serial.print(F(" level=")); Serial.print(k1.stable);
  Serial.println(k1.stable == LOW ? F("  <-- LOW: 是否按住？D0 须外接 10k 上拉") : F(""));
  if (bootKey2Held) Serial.println(F("[BOOT] KEY2 held at boot -> ignored until released"));
  Serial.print(F("[BOOT] idle A1..A3 read=")); Serial.print(digitalRead(PIN_MP3_A1));
  Serial.print(digitalRead(PIN_MP3_A2)); Serial.println(digitalRead(PIN_MP3_A3));
  u8g2.begin(); u8g2.enableUTF8Print(); u8g2.setFontDirection(0);
  render();
}

void loop(){
  servicePulse();
  uint32_t now = millis();
  if (!mp3Ready && now >= MP3_BOOT_MS) mp3Ready = true;

  if (fallingEdge(k1)) {
    /* 下一首并立即播放；若被忽略（读卡/间隔），曲目号也不变，避免屏幕和声音对不上 */
    uint8_t prev = track;
    track = (track >= TRACK_TOTAL) ? 1 : (uint8_t)(track + 1);
    if (!tryPlay(F("[KEY1]"))) { track = prev; }
  }
  bool k2Edge = fallingEdge(k2);
  if (bootKey2Held && k2.stable == HIGH) bootKey2Held = false;   /* 开机按住的 KEY2 松开后才生效 */
  else if (k2Edge && !bootKey2Held) tryPlay(F("[KEY2]"));

  if (playing) {
    now = millis(); // [CODEX审查修改] 按键可能更新playStartMs，须重新取时间，防止无符号减法下溢
    uint32_t el = (uint32_t)(now - playStartMs);
    if (el >= PLAY_SHOW_MS) {
      playing = false;
      Serial.print(F("[PLAY] done, back to main track=")); Serial.println(track);
      render();
    } else if ((uint32_t)(now - lastFrameMs) >= VIZ_FRAME_MS) {
      lastFrameMs = now; render();
    }
  }
}
