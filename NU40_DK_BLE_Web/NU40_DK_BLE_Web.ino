#include <bluefruit.h>
#include <Adafruit_GFX.h>
#include "Adafruit_GC9A01A.h"
#include <string.h>
#include <math.h>
#include <stdio.h>
#include "characters_new.h"
#include "like_image.h"
#include "received_like_image.h"
#include "friend_request_sent_image.h"
#include "friend_request_received_image.h"
#include "friends_made_image.h"
#include "korean_font.h"

// ========================================
// 1. 보드 선택
// 네 보드: 1 / 친구 보드: 2
// ========================================
#define MY_BOARD_ID 2

#if MY_BOARD_ID == 1

  #define TFT_SCK  43
  #define TFT_MOSI 44
  #define TFT_DC   45
  #define TFT_CS   46
  #define TFT_RST  47

  #define LED_R 14   // P0.14
  #define LED_G 15   // P0.15
  #define LED_B 16   // P0.16
  #define BUTTON_PIN 24 // P0.24 — 보드 1의 기존 정상 동작 핀

#else

  #define TFT_SCK  19
  #define TFT_MOSI 20
  #define TFT_DC   21
  #define TFT_CS   22
  #define TFT_RST  23

  #define LED_R 11   // P0.11
  #define LED_G 12   // P0.12
  #define LED_B 24   // P0.24
  #define BUTTON_PIN 25 // P0.25

#endif

// ========================================
// 2. 객체 및 BLE 설정
// ========================================
Adafruit_GC9A01A tft(
  TFT_CS, TFT_DC, TFT_MOSI,
  TFT_SCK, TFT_RST
);

BLEUart bleuart;

const char* DEVICE_NAME =
  MY_BOARD_ID == 1
  ? "PIXEL_FRIEND_01"
  : "PIXEL_FRIEND_02";

const int RSSI_THRESHOLD = -65;
const int FRIEND_SIGNAL_RSSI_THRESHOLD = -65;

const uint32_t DETECT_TIMEOUT = 8000;
const uint32_t PEER_SCREEN_HOLD_MS = 30000;
const uint32_t DETECTION_COOLDOWN_MS = 10000;
const uint32_t SIGNAL_TIME = 15000;

volatile uint8_t webConnections = 0;
volatile bool webReady = false;

// ========================================
// 3. 내 캐릭터 정보
// ========================================
int currentAvatar = -1;
char currentTime[6] = "--:--";
char currentNickname[31] = {0};
char peerNickname[31] = {0};
char currentIntro[121] = {0};
char peerIntro[121] = {0};
volatile bool peerNameChanged = false;
volatile bool peerProfileChanged = false;
volatile bool forcePeerProfileSend = false;
uint8_t peerIntroTotal = 0;
uint8_t peerIntroPartMask = 0;
uint8_t peerAboutId = 0;
uint32_t lastProfileAdvert = 0;
char lastSentPeerNickname[31] = {0};
char lastSentPeerIntro[121] = {0};
uint8_t lastSentPeerAvatar = 255;

// ========================================
// 4. 상대방 정보
// ========================================
volatile uint32_t lastFriendSeen = 0;
volatile uint32_t lastInteractionSeen = 0;
volatile bool seenFriend = false;

volatile uint8_t peerId = 0;
volatile uint8_t peerAvatar = 255;
volatile uint8_t peerHour = 255;
volatile uint8_t peerMinute = 255;

volatile uint8_t peerSignal = 0;
volatile uint8_t peerTarget = 0;
volatile bool peerDisplaying = false;
volatile bool peerSignalAccepted = false;

// ========================================
// 5. BLE 상호작용 신호
// 0 = 없음, 1 = 좋아요, 2 = 친구 신청, 3 = 수락/거절 응답
// ========================================
uint8_t mySignal = 0;
uint8_t myTarget = 0;
bool mySignalAccepted = false;

uint32_t signalUntil = 0;

uint32_t likeUntil = 0;
bool likeWasReceived = false;
bool peerLikeWasActive = false;

const uint32_t FRIEND_REQUEST_TIMEOUT_MS = 10000UL;
const uint32_t FRIEND_NOTICE_MS = 20000UL;
const uint32_t FRIEND_ACCEPTED_NOTICE_MS = 3000UL;
const uint32_t FRIEND_SCREEN_MS = 20000UL;
bool incomingFriendRequest = false;
bool outgoingFriendRequest = false;
uint32_t incomingDecisionDeadline = 0;
uint32_t outgoingRequestUntil = 0;
uint32_t friendNoticeUntil = 0;
uint32_t acceptedFriendScreenUntil = 0;
bool friendHandshakeLogged = false;
bool friendEventPendingAck = false;
uint8_t friendEventPendingId = 0;
uint32_t friendEventLastSent = 0;
uint32_t friendEventExpiresAt = 0;
bool peerProfilePendingAck = false;
uint8_t peerProfilePendingId = 0;
uint32_t peerProfileLastSent = 0;
uint32_t peerProfileExpiresAt = 0;
char pendingFriendEvents[4][192] = {{0}};
uint8_t pendingFriendHead = 0;
uint8_t pendingFriendCount = 0;
// 0=없음, 1=신청 보냄, 2=신청 받음, 3=친구 수락
uint8_t friendNoticeType = 0;
bool peerFriendRequestWasActive = false;
bool peerFriendResponseWasActive = false;

// ========================================
// 6. 화면 상태
// ========================================
bool wasDetectionEligible = false;
uint32_t friendDetectedAt = 0;
uint32_t peerDisplayUntil = 0;
uint32_t detectionIgnoreUntil = 0;
bool displayingPeer = false;
bool encounterLogged = false;

// 0=내 캐릭터, 1=상대 캐릭터, 2=좋아요, 3=친구 신청, 4=친구 수락
int displayedState = -1;

// ========================================
// 7. 버튼 상태
// ========================================
volatile uint32_t lastButtonEdgeMicros = 0;
volatile uint32_t lastButtonRelease = 0;
volatile uint8_t clickCount = 0;

void buttonEdgeISR() {
  const uint32_t edgeAt = micros();
  if ((uint32_t)(edgeAt - lastButtonEdgeMicros) < 30000UL) return;
  lastButtonEdgeMicros = edgeAt;

  // INPUT_PULLUP: the button is released when the pin reads HIGH.
  if (digitalRead(BUTTON_PIN) == HIGH && clickCount < 3) {
    clickCount++;
    lastButtonRelease = millis();
  }
}

// ========================================
// 8. LED 상태
// ========================================
bool ledState = false;
uint32_t lastLedChange = 0;

// ========================================
// 9. 웹 UART 명령
// ========================================
char command[160] = {0};
size_t commandLength = 0;

// ========================================
// 10. 색상
// ========================================
const uint32_t SCREEN_BG = 0xfff1f5;
const uint32_t FRAME_COLOR = 0xe997b3;
const uint32_t CLOCK_BG = 0xffffff;
const uint32_t CLOCK_TEXT = 0x503f48;

uint16_t rgb(uint32_t hex) {
  return tft.color565(
    (hex >> 16) & 255,
    (hex >> 8) & 255,
    hex & 255
  );
}

// ========================================
// 11. LED 제어
// ========================================
void ledOff() {
  digitalWrite(LED_R, LOW);
  digitalWrite(LED_G, LOW);

#if LED_B >= 0
  digitalWrite(LED_B, LOW);
#endif
}

void ledAlert(bool on) {
  // 양쪽 보드 모두 초록 LED로 발견 알림
  digitalWrite(LED_G, on ? HIGH : LOW);
}

// ========================================
// 12. 캐릭터 그리기
// ========================================
void drawAvatar(int index) {

  if (index < 0 || index > 4) return;

  const uint16_t* art =
    newCharacterSprites[index];

  for (int y = 0; y < 80; y++) {

    for (int x = 0; x < 80; x++) {

      uint16_t color =
        pgm_read_word(
          &art[y * 80 + x]
        );

      tft.fillRect(
        40 + x * 2,
        17 + y * 2,
        2, 2,
        color
      );
    }
  }
}

// ========================================
// 13. 원형 캐릭터 마스킹
// ========================================
void maskAvatarIntoCircle() {

  const int cx = 120;
  const int cy = 97;
  const int radius = 76;

  uint16_t bg = rgb(SCREEN_BG);

  for (int x = 40; x < 200; x++) {

    int dx = x - cx;

    int span =
      abs(dx) <= radius
      ? (int)sqrtf(
          (float)(radius * radius - dx * dx)
        )
      : -1;

    if (span < 0) {

      tft.drawFastVLine(
        x, 17, 160, bg
      );

    } else {

      int top = cy - span;
      int bottom = cy + span;

      if (top > 17) {
        tft.drawFastVLine(
          x, 17, top - 17, bg
        );
      }

      if (bottom < 176) {
        tft.drawFastVLine(
          x, bottom + 1,
          176 - bottom, bg
        );
      }
    }
  }

  tft.drawCircle(
    cx, cy, 78, rgb(FRAME_COLOR)
  );

  tft.drawCircle(
    cx, cy, 79, rgb(FRAME_COLOR)
  );
}

// ========================================
// 14. 시간 표시
// ========================================
void drawTime(const char* timeText) {

  tft.fillRoundRect(
    55, 185, 130, 42, 18,
    rgb(CLOCK_BG)
  );

  tft.drawRoundRect(
    55, 185, 130, 42, 18,
    rgb(FRAME_COLOR)
  );

  tft.setTextSize(3);
  tft.setTextColor(rgb(CLOCK_TEXT));

  tft.setCursor(75, 194);
  tft.print(timeText);
}

// ========================================
// 15. 내 캐릭터 화면
// ========================================
void showMyDisplay() {

  tft.fillScreen(rgb(SCREEN_BG));

  if (currentAvatar >= 0 &&
      currentAvatar <= 4) {

    drawAvatar(currentAvatar);
    maskAvatarIntoCircle();

  } else {

    tft.setTextSize(2);
    tft.setTextColor(rgb(CLOCK_TEXT));

    tft.setCursor(45, 100);
    tft.print("PIXEL FRIEND");
  }

  drawTime(currentTime);
}

// UTF-8 닉네임을 가운데 표시합니다. 한글은 내장 12x12 글꼴을 사용합니다.
void drawNickname(const char* nickname) {
  if (!nickname || !nickname[0]) return;

  int charCount = 0;
  for (const uint8_t* p = (const uint8_t*)nickname; *p; ++p) {
    if ((*p & 0xC0) != 0x80) ++charCount;
  }

  int x = (240 - charCount * 12) / 2;
  const int y = 196;
  const uint16_t ink = rgb(CLOCK_TEXT);
  const uint16_t paper = rgb(CLOCK_BG);
  const uint8_t* p = (const uint8_t*)nickname;

  while (*p) {
    uint32_t codepoint;
    uint8_t first = *p++;
    if (first < 0x80) {
      codepoint = first;
    } else if ((first & 0xE0) == 0xC0 && p[0]) {
      codepoint = ((uint32_t)(first & 0x1F) << 6) | (p[0] & 0x3F);
      ++p;
    } else if ((first & 0xF0) == 0xE0 && p[0] && p[1]) {
      codepoint = ((uint32_t)(first & 0x0F) << 12) |
                  ((uint32_t)(p[0] & 0x3F) << 6) |
                  (p[1] & 0x3F);
      p += 2;
    } else {
      codepoint = '?';
    }

    if (codepoint >= 0xAC00 && codepoint <= 0xD7A3) {
      const uint16_t glyph = (uint16_t)(codepoint - 0xAC00);
      for (int gy = 0; gy < 12; ++gy) {
        const uint8_t left = pgm_read_byte(&koreanSyllableFont[glyph * 24 + gy * 2]);
        const uint8_t right = pgm_read_byte(&koreanSyllableFont[glyph * 24 + gy * 2 + 1]);
        for (int gx = 0; gx < 12; ++gx) {
          const bool set = gx < 8
            ? (left & (0x80 >> gx)) != 0
            : (right & (0x80 >> (gx - 8))) != 0;
          if (set) tft.drawPixel(x + gx, y + gy, ink);
        }
      }
    } else if (codepoint >= 32 && codepoint <= 126) {
      tft.setTextSize(2);
      tft.setTextColor(ink, paper);
      tft.setCursor(x, y - 1);
      tft.write((uint8_t)codepoint);
    }
    x += 12;
  }
}

// ========================================
// 16. 상대방 발견 화면
// ========================================
void showPeerDisplay() {

  uint8_t avatar = peerAvatar;

  tft.fillScreen(rgb(SCREEN_BG));

  if (avatar <= 4) {

    drawAvatar(avatar);
    maskAvatarIntoCircle();

  } else {

    uint16_t pink =
      tft.color565(255, 100, 170);

    tft.fillCircle(100, 80, 25, pink);
    tft.fillCircle(140, 80, 25, pink);

    tft.fillTriangle(
      77, 90,
      163, 90,
      120, 145,
      pink
    );
  }

  tft.fillRoundRect(40, 188, 160, 34, 12, rgb(CLOCK_BG));
  tft.drawRoundRect(40, 188, 160, 34, 12, rgb(FRAME_COLOR));
  drawNickname(peerNickname[0] ? peerNickname : "FRIEND");
}

void sendOrQueueBoardEvent(const char* event);

void sendOrQueueFriendEvent() {
  if (friendHandshakeLogged || peerId < 1 || peerId > 2 || peerAvatar > 4) return;
  friendHandshakeLogged = true;
  friendEventPendingAck = true;
  friendEventPendingId = peerId;
  friendEventLastSent = millis();
  friendEventExpiresAt = friendEventLastSent + 30000UL;
  char event[24];
  snprintf(event, sizeof(event), "FRIEND:%u:%u", peerId, peerAvatar);
  sendOrQueueBoardEvent(event);
}

void sendOrQueueBoardEvent(const char* event) {
  if (!event || !event[0]) return;
  if (webReady) {
    bleuart.println(event);
  } else if (pendingFriendCount < 4) {
    const uint8_t slot = (pendingFriendHead + pendingFriendCount) % 4;
    strncpy(pendingFriendEvents[slot], event, sizeof(pendingFriendEvents[slot]) - 1);
    pendingFriendEvents[slot][sizeof(pendingFriendEvents[slot]) - 1] = '\0';
    pendingFriendCount++;
  }
}

void flushPendingFriendEvents() {
  while (pendingFriendCount > 0) {
    bleuart.println(pendingFriendEvents[pendingFriendHead]);
    delay(25);
    pendingFriendEvents[pendingFriendHead][0] = '\0';
    pendingFriendHead = (pendingFriendHead + 1) % 4;
    pendingFriendCount--;
  }
}

void sendPeerProfileInSmallPackets(uint8_t id, uint8_t avatar,
                                   const char* nickname, const char* intro) {
  char combined[152] = {0};
  snprintf(combined, sizeof(combined), "%s|%s",
           nickname && nickname[0] ? nickname : "친구",
           intro ? intro : "");
  const size_t length = strlen(combined);
  uint8_t total = 0;
  size_t position = 0;
  while (position < length) {
    uint8_t chunkBytes = 0;
    while (position < length) {
      const uint8_t first = (uint8_t)combined[position];
      uint8_t charBytes = first < 0x80 ? 1 :
        ((first & 0xE0) == 0xC0 ? 2 :
         ((first & 0xF0) == 0xE0 ? 3 :
          ((first & 0xF8) == 0xF0 ? 4 : 1)));
      if (position + charBytes > length) charBytes = 1;
      if (chunkBytes && chunkBytes + charBytes > 5) break;
      chunkBytes += charBytes;
      position += charBytes;
    }
    total++;
  }

  position = 0;
  uint8_t part = 0;
  while (position < length && part < total) {
    const size_t start = position;
    uint8_t chunkBytes = 0;
    while (position < length) {
      const uint8_t first = (uint8_t)combined[position];
      uint8_t charBytes = first < 0x80 ? 1 :
        ((first & 0xE0) == 0xC0 ? 2 :
         ((first & 0xF0) == 0xE0 ? 3 :
          ((first & 0xF8) == 0xF0 ? 4 : 1)));
      if (position + charBytes > length) charBytes = 1;
      if (chunkBytes && chunkBytes + charBytes > 5) break;
      chunkBytes += charBytes;
      position += charBytes;
    }
    char packet[20] = {0};
    const int headerLength = snprintf(packet, sizeof(packet), "P:%u:%u:%u:%u:",
                                      id, avatar, part, total);
    if (headerLength > 0 && (size_t)headerLength + chunkBytes < sizeof(packet)) {
      memcpy(packet + headerLength, combined + start, chunkBytes);
      packet[headerLength + chunkBytes] = '\0';
      // Keep the complete notification (including println's CRLF) within 20 bytes.
      bleuart.println(packet);
      delay(8);
    }
    part++;
  }
}

void showPaletteNotification(const uint8_t* pixels, const uint16_t* palette) {
  tft.fillScreen(GC9A01A_WHITE);
  uint16_t row[160];
  for (int y = 0; y < 160; ++y) {
    for (int x = 0; x < 160; ++x) {
      const uint8_t index = pgm_read_byte(pixels + y * 160 + x);
      row[x] = pgm_read_word(palette + index);
    }
    tft.drawRGBBitmap(40, 40 + y, row, 160, 1);
  }
}

void showLikeDisplay() {
  showPaletteNotification(likeImageIndex, likeImagePalette);
}

void showLikeReceivedDisplay() {
  showPaletteNotification(receivedLikeImageIndex, receivedLikeImagePalette);
}

void showFriendRequestSentDisplay() {
  showPaletteNotification(friendRequestSentIndex, friendRequestSentPalette);
}

void showFriendRequestReceivedDisplay() {
  showPaletteNotification(friendRequestReceivedIndex, friendRequestReceivedPalette);
}

void showFriendsMadeDisplay() {
  showPaletteNotification(friendsMadeIndex, friendsMadePalette);
}

void beginFriendshipAccepted(uint32_t now) {
  incomingFriendRequest = false;
  outgoingFriendRequest = false;
  friendNoticeType = 3;
  friendNoticeUntil = now + FRIEND_ACCEPTED_NOTICE_MS;
  acceptedFriendScreenUntil = friendNoticeUntil + FRIEND_SCREEN_MS;
  peerDisplayUntil = 0;
  displayedState = -1;
  forcePeerProfileSend = true;
  lastSentPeerAvatar = 255;
  sendOrQueueFriendEvent();
}

// ========================================
// 17. 친구 상태 화면
// ========================================
void showFriendScreen(const char* title) {

  uint8_t avatar = peerAvatar;

  tft.fillScreen(rgb(SCREEN_BG));

  if (avatar <= 4) {

    drawAvatar(avatar);
    maskAvatarIntoCircle();

  } else {

    tft.fillCircle(
      120, 95, 54,
      rgb(FRAME_COLOR)
    );
  }

  tft.setTextColor(rgb(CLOCK_TEXT));
  tft.setTextSize(2);
  tft.setCursor(20, 194);
  tft.print(title);
}

// ========================================
// 18. BLE 광고 설정
// ========================================

// 광고 데이터 형식:
// [0] 회사 ID 0xFF
// [1] 회사 ID 0xFF
// [2] 보드 ID
// [3] 캐릭터 ID
// [4] 시
// [5] 분
// [6] 신호 + 대상 보드 ID

void refreshAdvert() {

  uint8_t hour = 255;
  uint8_t minute = 255;

  if (strlen(currentTime) == 5 &&
      currentTime[2] == ':') {

    hour =
      (currentTime[0] - '0') * 10 +
      (currentTime[1] - '0');

    minute =
      (currentTime[3] - '0') * 10 +
      (currentTime[4] - '0');
  }

  uint8_t packedSignal =
    (mySignal & 0x03) |
    ((myTarget & 0x03) << 2) |
    (displayingPeer ? 0x10 : 0) |
    (mySignalAccepted ? 0x20 : 0);

  uint8_t data[7] = {
    0xFF, 0xFF,
    MY_BOARD_ID,
    currentAvatar >= 0
      ? (uint8_t)currentAvatar
      : (uint8_t)255,
    hour,
    minute,
    packedSignal
  };

  char boardName[2] = {(char)('0' + MY_BOARD_ID), '\0'};
  Bluefruit.setName(boardName);

  // Keep the original nickname packet intact; rotate only the additional intro packets.
  static bool sendIntroPacket = false;
  static uint8_t introPart = 0;
  uint8_t nicknameData[25] = {0xFF, 0xFF, 0xF0, MY_BOARD_ID, 0};
  uint8_t nicknameCount = 0;
  const uint8_t* nicknameBytes = (const uint8_t*)currentNickname;
  while (*nicknameBytes && nicknameCount < 10) {
    uint32_t codepoint;
    uint8_t first = *nicknameBytes++;
    if (first < 0x80) codepoint = first;
    else if ((first & 0xE0) == 0xC0 && nicknameBytes[0]) {
      codepoint = ((uint32_t)(first & 0x1F) << 6) | (nicknameBytes[0] & 0x3F);
      ++nicknameBytes;
    } else if ((first & 0xF0) == 0xE0 && nicknameBytes[0] && nicknameBytes[1]) {
      codepoint = ((uint32_t)(first & 0x0F) << 12) |
                  ((uint32_t)(nicknameBytes[0] & 0x3F) << 6) |
                  (nicknameBytes[1] & 0x3F);
      nicknameBytes += 2;
    } else codepoint = '?';
    nicknameData[5 + nicknameCount * 2] = (uint8_t)(codepoint >> 8);
    nicknameData[6 + nicknameCount * 2] = (uint8_t)codepoint;
    ++nicknameCount;
  }
  nicknameData[4] = nicknameCount;

  const size_t introLength = strlen(currentIntro);
  const uint8_t introTotal = introLength ? (introLength + 17) / 18 : 1;
  if (introPart >= introTotal) introPart = 0;
  const size_t introOffset = (size_t)introPart * 18;
  const uint8_t introChunkLength = introOffset < introLength
      ? (uint8_t)min((size_t)18, introLength - introOffset) : 0;
  uint8_t introData[25] = {0xFF, 0xFF, 0xF2, MY_BOARD_ID,
                           introPart, introTotal, introChunkLength};
  if (introChunkLength) memcpy(introData + 7, currentIntro + introOffset, introChunkLength);
  const bool useIntroPacket = sendIntroPacket;
  if (useIntroPacket) {
    introPart++;
    if (introPart >= introTotal) introPart = 0;
  }
  sendIntroPacket = !sendIntroPacket;

  Bluefruit.Advertising.stop();

  Bluefruit.Advertising.clearData();
  Bluefruit.ScanResponse.clearData();

  bool flagsOK =
    Bluefruit.Advertising.addFlags(
      BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE
    );

  bool uartOK =
    Bluefruit.Advertising.addService(bleuart);

  bool dataOK =
    Bluefruit.Advertising.addManufacturerData(
      data, sizeof(data)
    );

  bool nameOK = Bluefruit.ScanResponse.addName();
  bool profileOK = useIntroPacket
    ? Bluefruit.ScanResponse.addManufacturerData(introData, 7 + introChunkLength)
    : Bluefruit.ScanResponse.addManufacturerData(nicknameData, 5 + nicknameCount * 2);

  if (!flagsOK || !uartOK ||
      !dataOK || !profileOK || !nameOK) {

    Serial.println(
      "ERROR: BLE advertising data"
    );

    return;
  }

  // 웹에 1개 연결되어도
  // 남은 Peripheral 슬롯에서 광고 유지
  if (webConnections < 2) {

    if (!Bluefruit.Advertising.start(0)) {

      Serial.println(
        "ERROR: advertising start"
      );
    }
  }
}

// ========================================
// 19. 친구 신호 전송
// ========================================
void publishSignal(
  uint8_t signal,
  uint8_t target,
  bool accepted = false
) {

  mySignal = signal;
  myTarget = target;
  mySignalAccepted = accepted;

  signalUntil = millis() + SIGNAL_TIME;

  refreshAdvert();
}

// ========================================
// 20. BLE 연결 콜백
// ========================================
void connect_callback(
  uint16_t conn_handle
) {

  if (webConnections < 2) {
    webConnections++;
  }

  Serial.println("BLE CONNECTED");

  // 웹 연결 뒤에도 광고 재개
  if (webConnections < 2) {

    if (!Bluefruit.Advertising.isRunning()) {

      Bluefruit.Advertising.start(0);
    }
  }
}

void disconnect_callback(
  uint16_t conn_handle,
  uint8_t reason
) {

  if (webConnections > 0) {
    webConnections--;
  }

  Serial.println("BLE DISCONNECTED");
  if (webConnections == 0) webReady = false;

  // 연결이 끊어지면 다시 광고
  if (webConnections < 2 &&
      !Bluefruit.Advertising.isRunning()) {

    Bluefruit.Advertising.start(0);
  }
}

// ========================================
// 21. 상대 보드 스캔
// ========================================
void scan_callback(
  ble_gap_evt_adv_report_t* report
) {

  uint8_t data[32] = {0};

  uint8_t len =
    Bluefruit.Scanner.parseReportByType(
      report,
      BLE_GAP_AD_TYPE_MANUFACTURER_SPECIFIC_DATA,
      data,
      sizeof(data)
    );

  // Preserve the original UTF-16 nickname format; receive intro chunks separately.
  if (len >= 5 && data[0] == 0xFF && data[1] == 0xFF &&
      data[2] == 0xF0 && data[3] >= 1 && data[3] <= 2 &&
      data[3] != MY_BOARD_ID && data[4] <= 10 &&
      len >= 5 + data[4] * 2 && report->rssi >= FRIEND_SIGNAL_RSSI_THRESHOLD) {
    char nextNickname[31] = {0};
    size_t out = 0;
    for (uint8_t i = 0; i < data[4] && out < sizeof(nextNickname) - 1; ++i) {
      const uint16_t codepoint = ((uint16_t)data[5 + i * 2] << 8) | data[6 + i * 2];
      if (codepoint < 0x80 && out + 1 < sizeof(nextNickname)) nextNickname[out++] = (char)codepoint;
      else if (codepoint < 0x800 && out + 2 < sizeof(nextNickname)) {
        nextNickname[out++] = (char)(0xC0 | (codepoint >> 6));
        nextNickname[out++] = (char)(0x80 | (codepoint & 0x3F));
      } else if (out + 3 < sizeof(nextNickname)) {
        nextNickname[out++] = (char)(0xE0 | (codepoint >> 12));
        nextNickname[out++] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
        nextNickname[out++] = (char)(0x80 | (codepoint & 0x3F));
      }
    }
    nextNickname[out] = '\0';
    if (strcmp(peerNickname, nextNickname) != 0) {
      strcpy(peerNickname, nextNickname);
      peerNameChanged = true;
    }
  }

  if (len >= 7 && data[0] == 0xFF && data[1] == 0xFF &&
      data[2] == 0xF2 && data[3] >= 1 && data[3] <= 2 &&
      data[3] != MY_BOARD_ID && data[5] >= 1 && data[5] <= 7 &&
      data[4] < data[5] && data[6] <= 18 && len >= 7 + data[6] &&
      report->rssi >= FRIEND_SIGNAL_RSSI_THRESHOLD) {
    const uint8_t id = data[3], part = data[4], total = data[5];
    if (peerAboutId != id) {
      peerAboutId = id;
      peerIntroPartMask = 0;
      peerIntroTotal = 0;
      peerIntro[0] = '\0';
    }
    const size_t offset = (size_t)part * 18;
    if (offset + data[6] < sizeof(peerIntro)) {
      // Repeated part 0 is normal in BLE advertisements. Resetting on
      // every copy prevented multi-packet Korean introductions completing.
      if (peerIntroTotal != total) {
        peerIntroTotal = total;
        peerIntroPartMask = 0;
        memset(peerIntro, 0, sizeof(peerIntro));
      }
      // Allow duplicate fragments without emitting the same profile again.
      const uint8_t fullMask = (uint8_t)((1U << total) - 1U);
      const bool wasComplete = peerIntroPartMask == fullMask;
      const bool fragmentChanged =
        (peerIntroPartMask & (1U << part)) == 0 ||
        memcmp(peerIntro + offset, data + 7, data[6]) != 0;
      if (fragmentChanged) {
        memcpy(peerIntro + offset, data + 7, data[6]);
        // Only the final part terminates the full UTF-8 introduction.
        if (part == total - 1) peerIntro[offset + data[6]] = '\0';
        peerIntroPartMask |= (uint8_t)(1U << part);
      }
      if (peerIntroPartMask == fullMask && (!wasComplete || fragmentChanged)) {
        peerProfileChanged = true;
      }
    }
  }

  // 양쪽 모두 동일한 7바이트 형식
  if (len == 7 &&
      data[0] == 0xFF &&
      data[1] == 0xFF &&
      data[2] >= 1 &&
      data[2] <= 2 &&
      data[2] != MY_BOARD_ID &&
      report->rssi >= FRIEND_SIGNAL_RSSI_THRESHOLD) {

    const uint32_t seenAt = millis();
    lastInteractionSeen = seenAt;
    if (report->rssi >= RSSI_THRESHOLD) {
      lastFriendSeen = seenAt;
      seenFriend = true;
    }

    peerId = data[2];
    peerAvatar = data[3];
    peerHour = data[4];
    peerMinute = data[5];

    peerSignal = data[6] & 0x03;
    peerTarget = (data[6] >> 2) & 0x03;
    peerDisplaying = (data[6] & 0x10) != 0;
    peerSignalAccepted = (data[6] & 0x20) != 0;
  }

  Bluefruit.Scanner.resume();
}

// ========================================
// 22. 웹사이트 명령어 처리
// ========================================
void handleCommand(const char* line) {

  if (strcmp(line, "RESET") == 0) {

    currentAvatar = -1;
    currentIntro[0] = '\0';
    peerIntro[0] = peerNickname[0] = '\0';
    peerAboutId = 0;
    peerIntroPartMask = 0;
    peerIntroTotal = 0;
    peerProfileChanged = false;
    forcePeerProfileSend = false;
    lastSentPeerNickname[0] = lastSentPeerIntro[0] = '\0';
    lastSentPeerAvatar = 255;
    strcpy(currentTime, "--:--");
    currentNickname[0] = '\0';
    mySignal = 0;
    myTarget = 0;
    mySignalAccepted = false;
    signalUntil = 0;
    likeUntil = 0;
    incomingFriendRequest = false;
    outgoingFriendRequest = false;
    friendHandshakeLogged = false;
    friendEventPendingAck = false;
    peerProfilePendingAck = false;
    friendNoticeType = 0;
    friendNoticeUntil = 0;
    acceptedFriendScreenUntil = 0;
    peerDisplayUntil = 0;
    displayingPeer = false;
    encounterLogged = false;
    pendingFriendHead = 0;
    pendingFriendCount = 0;
    for (uint8_t i = 0; i < 4; ++i) pendingFriendEvents[i][0] = '\0';
    refreshAdvert();
    showMyDisplay();
    displayedState = 0;
    Serial.println("PROFILE RESET");

  } else if (strcmp(line, "HELLO") == 0) {

    webReady = true;
    flushPendingFriendEvents();
    Serial.println("Web Bluetooth ready");

  } else if (strncmp(line, "FRIEND_ACK:", 11) == 0) {
    const int acknowledgedId = atoi(line + 11);
    if (friendEventPendingAck && acknowledgedId == friendEventPendingId) {
      friendEventPendingAck = false;
    }

  } else if (strncmp(line, "PROFILE_ACK:", 12) == 0) {
    const int acknowledgedId = atoi(line + 12);
    if (peerProfilePendingAck && acknowledgedId == peerProfilePendingId) {
      peerProfilePendingAck = false;
    }

  } else if (strncmp(line, "GET_PROFILE:", 12) == 0) {
    const int requestedPeerId = atoi(line + 12);
    if (requestedPeerId >= 1 && requestedPeerId <= 2 &&
        requestedPeerId == peerId && requestedPeerId == peerAboutId &&
        peerAvatar <= 4) {
      forcePeerProfileSend = true;
    }

  } else if (strncmp(line, "ABOUT:", 6) == 0) {
    strncpy(currentIntro, line + 6, sizeof(currentIntro) - 1);
    currentIntro[sizeof(currentIntro) - 1] = '\0';
    refreshAdvert();

  } else if (
    strncmp(line, "DISPLAY:", 8) == 0
  ) {

    int avatar = -1;
    int hh = -1;
    int mm = -1;
    char nickname[31] = {0};

    int result = sscanf(
      line + 8,
      "%d:%d:%d:%30[^\r\n]",
      &avatar,
      &hh,
      &mm,
      nickname
    );

    if (result >= 3 &&
        avatar >= 0 &&
        avatar <= 4 &&
        hh >= 0 &&
        hh <= 23 &&
        mm >= 0 &&
        mm <= 59) {

      bool avatarChanged =
        currentAvatar != avatar;

      char newTime[6];

      snprintf(
        newTime,
        sizeof(newTime),
        "%02d:%02d",
        hh, mm
      );

      bool timeChanged =
        strcmp(currentTime, newTime) != 0;
      bool nicknameChanged = false;
      if (result == 4 && nickname[0]) {
        nicknameChanged = strcmp(currentNickname, nickname) != 0;
        if (nicknameChanged) strcpy(currentNickname, nickname);
      }

      currentAvatar = avatar;
      strcpy(currentTime, newTime);

      if (avatarChanged || timeChanged || nicknameChanged) {
        refreshAdvert();
      }

      if (displayedState == 0 ||
          displayedState == -1) {

        if (avatarChanged) {
          showMyDisplay();
        } else if (timeChanged) {
          drawTime(currentTime);
        }
      }

      Serial.println("DISPLAY OK");

    } else {

      Serial.println("DISPLAY ERROR");
    }
  }
}

// ========================================
// 23. SETUP
// ========================================
void setup() {

  Serial.begin(115200);

  pinMode(LED_R, OUTPUT);
  pinMode(LED_G, OUTPUT);

#if LED_B >= 0
  pinMode(LED_B, OUTPUT);
#endif

  pinMode(BUTTON_PIN, INPUT_PULLUP);
  lastButtonEdgeMicros = micros();
  attachInterrupt(digitalPinToInterrupt(BUTTON_PIN), buttonEdgeISR, CHANGE);

  ledOff();

  // 디스플레이
  tft.begin();
  showMyDisplay();

  // BLE 초기화
  // Peripheral 2개 / Central 1개
  Bluefruit.begin(2, 1);

  Bluefruit.setName(DEVICE_NAME);
  Bluefruit.setTxPower(0);

  bleuart.begin();

  // BLE 연결 콜백
  Bluefruit.Periph.setConnectCallback(
    connect_callback
  );

  Bluefruit.Periph.setDisconnectCallback(
    disconnect_callback
  );

  // 광고 설정
  Bluefruit.Advertising.restartOnDisconnect(
    true
  );

  Bluefruit.Advertising.setInterval(
    80, 80
  );

  refreshAdvert();

  // 상대 보드 검색
  Bluefruit.Scanner.setRxCallback(
    scan_callback
  );

  // Keep the scan window open continuously so short advertising restarts
  // cannot make a friend request disappear between scan windows.
  Bluefruit.Scanner.setInterval(
    32, 32
  );

  // 제조사 데이터가 기본 광고에 존재
  Bluefruit.Scanner.useActiveScan(true);

  if (!Bluefruit.Scanner.start(0)) {
    Serial.println("ERROR: scanner start");
  }

  Serial.print("BOARD ID: ");
  Serial.println(MY_BOARD_ID);

  Serial.println("PIXEL FRIEND STARTED");
}

// ========================================
// 24. LOOP
// ========================================
void loop() {

  uint32_t now = millis();

  // Cycle the BLE scan-response fragments so peers can reconstruct the full profile.
  if (now - lastProfileAdvert >= 500UL) {
    lastProfileAdvert = now;
    refreshAdvert();
  }

  // ------------------------------------
  // 1. 친구 감지
  // ------------------------------------
  const bool nearby =
    seenFriend &&
    (now - lastFriendSeen < DETECT_TIMEOUT);
  const bool interactionNearby =
    (now - lastInteractionSeen < DETECT_TIMEOUT);
  const bool cooldownActive =
    detectionIgnoreUntil != 0 &&
    (int32_t)(now - detectionIgnoreUntil) < 0;
  const bool detectionEligible = nearby && !cooldownActive;

  if (detectionEligible && !wasDetectionEligible) {
    encounterLogged = false;
    friendDetectedAt = now;
    peerDisplayUntil = now + PEER_SCREEN_HOLD_MS;
    displayingPeer = true;
    refreshAdvert();
    detectionIgnoreUntil = peerDisplayUntil + DETECTION_COOLDOWN_MS;
    displayedState = -1;
    Serial.println("FRIEND DETECTED!");
  }
  wasDetectionEligible = detectionEligible;

  if (!nearby && !displayingPeer && !cooldownActive) {
    encounterLogged = false;
  }
  if (nearby && displayingPeer && peerDisplaying && !encounterLogged &&
      peerAvatar <= 4 && peerId >= 1 && peerId <= 2 && peerNickname[0]) {
    char meeting[64];
    snprintf(meeting, sizeof(meeting), "MEET:%u:%u:%s", peerId, peerAvatar, peerNickname);
    sendOrQueueBoardEvent(meeting);
    encounterLogged = true;
    Serial.println("MUTUAL SCREEN SHARE: MEETING RECORDED");
  }

  if (displayingPeer && peerDisplayUntil != 0 &&
      (int32_t)(now - peerDisplayUntil) >= 0) {
    displayingPeer = false;
    refreshAdvert();
  }

  if (acceptedFriendScreenUntil != 0 &&
      (int32_t)(now - acceptedFriendScreenUntil) < 0 &&
      !friendHandshakeLogged) {
    sendOrQueueFriendEvent();
  }

  const bool peerIntroReady = peerAboutId == peerId && peerIntroTotal > 0 &&
    peerIntroPartMask == (uint8_t)((1U << peerIntroTotal) - 1U);
  if (peerIntroReady && (forcePeerProfileSend || peerProfileChanged) && webReady &&
      peerId >= 1 && peerId <= 2 && peerAvatar <= 4 && peerNickname[0]) {
    peerProfileChanged = false;
    forcePeerProfileSend = false;
    const char* peerNick = peerNickname;
    // Repeat each complete profile so a web page that just connected or just
    // added this friend can recover even if it missed an earlier BLE packet.
    sendPeerProfileInSmallPackets(peerId, peerAvatar, peerNick,
                                  peerIntroReady ? peerIntro : "");
    lastSentPeerAvatar = peerAvatar;
    strncpy(lastSentPeerNickname, peerNick, sizeof(lastSentPeerNickname) - 1);
    lastSentPeerNickname[sizeof(lastSentPeerNickname) - 1] = '\0';
    strncpy(lastSentPeerIntro, peerIntroReady ? peerIntro : "", sizeof(lastSentPeerIntro) - 1);
    lastSentPeerIntro[sizeof(lastSentPeerIntro) - 1] = '\0';
    peerProfilePendingAck = true;
    peerProfilePendingId = peerId;
    peerProfileLastSent = now;
    peerProfileExpiresAt = now + 30000UL;
  }

  if (friendEventPendingAck && webReady) {
    if ((int32_t)(now - friendEventExpiresAt) >= 0) {
      friendEventPendingAck = false;
    } else if (now - friendEventLastSent >= 1000UL) {
      char event[24];
      snprintf(event, sizeof(event), "FRIEND:%u:%u", friendEventPendingId, peerAvatar);
      bleuart.println(event);
      friendEventLastSent = now;
    }
  }

  if (peerProfilePendingAck && webReady) {
    if ((int32_t)(now - peerProfileExpiresAt) >= 0) {
      peerProfilePendingAck = false;
    } else if (now - peerProfileLastSent >= 2500UL) {
      sendPeerProfileInSmallPackets(peerProfilePendingId, lastSentPeerAvatar,
                                    lastSentPeerNickname, lastSentPeerIntro);
      peerProfileLastSent = now;
    }
  }

  // ------------------------------------
  // 2. 신호 만료
  // ------------------------------------
  if (mySignal != 0 &&
      (int32_t)(now - signalUntil) >= 0) {

    mySignal = 0;
    myTarget = 0;
    mySignalAccepted = false;

    refreshAdvert();
  }

  // ------------------------------------
  // 3. 버튼 입력
  // ------------------------------------
  uint8_t clicks = 0;
  uint32_t clickReleasedAt = 0;
  const uint32_t buttonCheckAt = millis();
  noInterrupts();
  if (clickCount > 0 && (int32_t)(buttonCheckAt - lastButtonRelease) > 450) {
    clicks = clickCount;
    clickReleasedAt = lastButtonRelease;
    clickCount = 0;
  }
  interrupts();

  if (clicks > 0) {

    if (clicks == 2 && (nearby || (incomingFriendRequest && interactionNearby))) {
      const bool acceptedInTime = incomingFriendRequest &&
        (int32_t)(incomingDecisionDeadline - clickReleasedAt) >= 0;
      if (acceptedInTime) {
        publishSignal(3, peerId, true);
        beginFriendshipAccepted(now);
        Serial.println("FRIEND REQUEST ACCEPTED");
      } else if (nearby && !outgoingFriendRequest) {
        publishSignal(2, peerId);
        outgoingFriendRequest = true;
        outgoingRequestUntil = now + FRIEND_NOTICE_MS;
        friendHandshakeLogged = false;
        acceptedFriendScreenUntil = 0;
        friendNoticeType = 1;
        friendNoticeUntil = now + FRIEND_NOTICE_MS;
        Serial.println("FRIEND REQUEST SENT");
      }
      displayedState = -1;
    } else if (clicks == 1 && nearby) {
      publishSignal(1, peerId);
      likeWasReceived = false;
      likeUntil = now + 3000UL;
      displayedState = -1;
      Serial.println("LIKE SENT");
    }
  }

  // 상대가 보낸 좋아요 신호는 한 번만 알림으로 표시합니다.
  const bool peerLikeActive =
    nearby &&
    peerTarget == MY_BOARD_ID &&
    peerSignal == 1;

  if (peerLikeActive && !peerLikeWasActive) {
    likeWasReceived = true;
    likeUntil = now + 3000UL;
    displayedState = -1;
    Serial.println("LIKE RECEIVED");
  }
  peerLikeWasActive = peerLikeActive;

  const bool peerFriendRequestActive =
    interactionNearby && peerTarget == MY_BOARD_ID && peerSignal == 2;
  if (peerFriendRequestActive && !peerFriendRequestWasActive) {
    incomingFriendRequest = true;
    incomingDecisionDeadline = now + FRIEND_REQUEST_TIMEOUT_MS;
    friendHandshakeLogged = false;
    acceptedFriendScreenUntil = 0;
    friendNoticeType = 2;
    friendNoticeUntil = now + FRIEND_NOTICE_MS;
    displayedState = -1;
    Serial.println("FRIEND REQUEST RECEIVED");
  }
  peerFriendRequestWasActive = peerFriendRequestActive;

  const bool peerFriendResponseActive =
    interactionNearby && peerTarget == MY_BOARD_ID && peerSignal == 3;
  if (peerFriendResponseActive && !peerFriendResponseWasActive) {
    if (peerSignalAccepted) {
      beginFriendshipAccepted(now);
      Serial.println("FRIENDSHIP CONFIRMED");
    } else {
      outgoingFriendRequest = false;
      friendNoticeType = 0;
      friendNoticeUntil = 0;
      acceptedFriendScreenUntil = 0;
      peerDisplayUntil = 0;
      displayedState = -1;
      Serial.println("FRIEND REQUEST REJECTED");
    }
  }
  peerFriendResponseWasActive = peerFriendResponseActive;

  if (incomingFriendRequest &&
      (int32_t)(now - incomingDecisionDeadline) >= 0 &&
      !(clickCount > 0 && (int32_t)(buttonCheckAt - lastButtonRelease) <= 450)) {
    incomingFriendRequest = false;
    friendNoticeType = 0;
    friendNoticeUntil = 0;
    acceptedFriendScreenUntil = 0;
    peerDisplayUntil = 0;
    displayedState = -1;
    if (interactionNearby) {
      publishSignal(3, peerId, false);
      Serial.println("FRIEND REQUEST TIMED OUT: REJECTED");
    }
  }
  if (outgoingFriendRequest &&
      (int32_t)(now - outgoingRequestUntil) >= 0) {
    outgoingFriendRequest = false;
  }
  if (friendNoticeType != 0 &&
      (int32_t)(now - friendNoticeUntil) >= 0) {
    friendNoticeType = 0;
    displayedState = -1;
  }

  if (peerNameChanged) {
    peerNameChanged = false;
    if (peerDisplayUntil != 0 &&
        (int32_t)(now - peerDisplayUntil) < 0 &&
        displayedState == 1) {
      displayedState = -1;
    }
  }

  // ------------------------------------
  // 5. 화면 상태 결정
  // ------------------------------------
  int screenState = 0;
  if (friendNoticeType == 3 &&
      (int32_t)(now - friendNoticeUntil) < 0) {
    screenState = 4;
  } else if ((friendNoticeType == 1 || friendNoticeType == 2) &&
             (int32_t)(now - friendNoticeUntil) < 0) {
    screenState = 3;
  } else if (acceptedFriendScreenUntil != 0 &&
             (int32_t)(now - friendNoticeUntil) >= 0 &&
             (int32_t)(now - acceptedFriendScreenUntil) < 0) {
    screenState = 5;
  } else if ((int32_t)(now - likeUntil) < 0) {
    screenState = 2;
  } else if (peerDisplayUntil != 0 &&
             (int32_t)(now - peerDisplayUntil) < 0) {
    screenState = 1;
  }

  // ------------------------------------
  // 6. 화면 변경
  // ------------------------------------
  if (screenState != displayedState) {
    displayedState = screenState;

    if (screenState == 2) {
      if (likeWasReceived) showLikeReceivedDisplay();
      else showLikeDisplay();
    } else if (screenState == 3) {
      if (friendNoticeType == 1) showFriendRequestSentDisplay();
      else showFriendRequestReceivedDisplay();
    } else if (screenState == 4) {
      showFriendsMadeDisplay();
    } else if (screenState == 5 || screenState == 1) {
      showPeerDisplay();
    } else {
      showMyDisplay();
    }
  }

  // ------------------------------------
  // 7. 발견 알림 LED
  // 최초 5초 점멸
  // ------------------------------------
  const bool alertActive =
    nearby &&
    (uint32_t)(now - friendDetectedAt) < 5000UL;

  if (alertActive) {
    if (now - lastLedChange >= 300UL) {
      lastLedChange = now;
      ledState = !ledState;
      ledAlert(ledState);
    }
  } else {
    // LED는 발견 후 5초가 지나거나 상대가 사라지면 즉시 끕니다.
    ledState = false;
    ledOff();
  }

  // ------------------------------------
  // 8. 웹사이트 UART 수신
  // ------------------------------------
  while (bleuart.available()) {

    char ch = (char)bleuart.read();

    if (ch == '\n') {

      command[commandLength] = '\0';

      if (commandLength > 0 &&
          command[commandLength - 1] == '\r') {

        command[commandLength - 1] = '\0';
      }

      handleCommand(command);
      commandLength = 0;

    } else if (
      commandLength < sizeof(command) - 1
    ) {

      command[commandLength++] = ch;

    } else {

      commandLength = 0;
    }
  }
}

