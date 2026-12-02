#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
extern "C" {
#include <user_interface.h>
}

constexpr uint8_t FLASH_BUTTON = 0;
constexpr uint8_t CHANNEL_MAX = 13;
constexpr uint16_t HISTORY_SIZE = 128;
constexpr uint32_t SAMPLE_INTERVALS[] = {100, 250, 500, 1000};
constexpr uint8_t INTERVAL_COUNT = sizeof(SAMPLE_INTERVALS) / sizeof(SAMPLE_INTERVALS[0]);
constexpr uint32_t LONG_PRESS_MS = 700;
uint8_t intervalIndex = 1; // Default: 250 ms
Adafruit_SSD1306 oled(128, 64, &Wire, -1);

volatile uint32_t rxCount = 0;
volatile int32_t rxRssiSum = 0;
uint32_t total = 0, rate = 0, lastSample = 0;
uint32_t history[HISTORY_SIZE] = {};
uint8_t channel = 1;
int meanRssi = 0;
bool hasRssi = false, oledReady = false;
bool rawButton = HIGH, stableButton = HIGH;
uint32_t buttonChanged = 0, buttonPressed = 0;
bool longPressHandled = false;

// Count only SDK reports containing frame data. No payloads or addresses stored.
void onRx(uint8_t *buf, uint16_t len) {
    if (!buf || len <= 12) return;
    ++rxCount;
    rxRssiSum += static_cast<int8_t>(buf[0]);
}

bool initOLED() {
    const uint8_t pins[][2] = {{14, 12}, {12, 14}};
    const uint8_t addresses[] = {0x3C, 0x3D};
    for (const auto &pair : pins) {
        Wire.begin(pair[0], pair[1]);
        Wire.setClock(100000);
        for (uint8_t addr : addresses) {
            Wire.beginTransmission(addr);
            if (Wire.endTransmission() == 0) {
                Serial.printf("OLED: SDA=%u SCL=%u ADDR=0x%02X\n",
                              pair[0], pair[1], addr);
                return oled.begin(SSD1306_SWITCHCAPVCC, addr, true, false);
            }
        }
    }
    Serial.println("OLED not found; serial output remains active.");
    return false;
}

// Two-color OLED: rows 0-14 yellow, rows 15-16 blank, rows 17-63 blue.
constexpr uint8_t OLED_GRAPH_Y = 17;
constexpr uint8_t OLED_GRAPH_HEIGHT = 64 - OLED_GRAPH_Y;

void drawScreen() {
    if (!oledReady) return;
    oled.clearDisplay();
    oled.setTextWrap(false);
    oled.setTextColor(SSD1306_WHITE);
    oled.setTextSize(1);

    // First row: channel, reports per second, refresh interval.
    oled.setCursor(0, 0);
    oled.printf("CH%02u", channel);
    oled.setCursor(30, 0);
    if (rate <= 9999999UL) oled.printf("P:%lu", static_cast<unsigned long>(rate));
    else oled.printf("P:%luK", static_cast<unsigned long>(rate / 1000));
    oled.setCursor(90, 0);
    oled.printf("%lums", static_cast<unsigned long>(SAMPLE_INTERVALS[intervalIndex]));

    // Second row: total reports and average RSSI in dBm.
    oled.setCursor(0, 8);
    oled.printf("T:%lu", static_cast<unsigned long>(total));
    oled.setCursor(84, 8);
    if (hasRssi) oled.printf("R:%d", meanRssi);
    else oled.print("R:--");

    // Entire blue area: 128 samples, one pixel per sample.
    uint32_t peak = 1;
    for (uint32_t v : history) if (v > peak) peak = v;
    for (uint16_t i = 0; i < HISTORY_SIZE; ++i) {
        uint8_t h = (static_cast<uint64_t>(history[i]) * OLED_GRAPH_HEIGHT) / peak;
        if (history[i] && !h) h = 1;
        if (h) oled.drawFastVLine(i, 64 - h, h, SSD1306_WHITE);
    }
    oled.display();
}

void selectChannel(uint8_t requested) {
    wifi_promiscuous_enable(0);
    if (!wifi_set_channel(requested)) {
        Serial.printf("Could not set channel %u\n", requested);
    }
    channel = wifi_get_channel();
    rxCount = 0;
    rxRssiSum = 0;
    total = 0;
    rate = 0;
    hasRssi = false;
    memset(history, 0, sizeof(history));
    lastSample = millis();
    wifi_promiscuous_enable(1);
    Serial.printf("Channel %u selected\n", channel);
    drawScreen();
}

void nextInterval() {
    intervalIndex = (intervalIndex + 1) % INTERVAL_COUNT;
    memset(history, 0, sizeof(history));
    Serial.printf("Refresh interval: %lu ms\n",
                  static_cast<unsigned long>(SAMPLE_INTERVALS[intervalIndex]));
    drawScreen();
}

void pollButton(uint32_t now) {
    const bool reading = digitalRead(FLASH_BUTTON);
    if (reading != rawButton) {
        rawButton = reading;
        buttonChanged = now;
    }
    if (reading != stableButton && now - buttonChanged >= 35) {
        stableButton = reading;
        if (stableButton == LOW) {
            buttonPressed = now;
            longPressHandled = false;
        } else if (!longPressHandled) {
            if (now - buttonPressed >= LONG_PRESS_MS) nextInterval();
            else selectChannel(channel >= CHANNEL_MAX ? 1 : channel + 1);
        }
    }
    if (stableButton == LOW && reading == LOW && !longPressHandled &&
        now - buttonPressed >= LONG_PRESS_MS) {
        longPressHandled = true;
        nextInterval();
    }
}

void setup() {
    Serial.begin(115200);
    pinMode(FLASH_BUTTON, INPUT_PULLUP);
    rawButton = stableButton = digitalRead(FLASH_BUTTON);
    buttonPressed = millis();
    longPressHandled = (stableButton == LOW);
    oledReady = initOLED();
    Serial.printf("Flash: %lu bytes (physical)\n",
                  static_cast<unsigned long>(ESP.getFlashChipRealSize()));

    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    wifi_station_set_auto_connect(0);
    wifi_station_disconnect();
    delay(100);
    wifi_set_promiscuous_rx_cb(onRx);
    selectChannel(1);
}

void loop() {
    pollButton(millis());
    const uint32_t now = millis();
    const uint32_t elapsed = now - lastSample;
    if (elapsed >= SAMPLE_INTERVALS[intervalIndex]) {
        noInterrupts();
        const uint32_t count = rxCount;
        const int32_t sum = rxRssiSum;
        rxCount = 0;
        rxRssiSum = 0;
        interrupts();
        lastSample = now;
        rate = (static_cast<uint64_t>(count) * 1000) / elapsed;
        total += count;
        hasRssi = count != 0;
        if (hasRssi) meanRssi = sum / static_cast<int32_t>(count);
        memmove(history, history + 1, (HISTORY_SIZE - 1) * sizeof(history[0]));
        history[HISTORY_SIZE - 1] = rate;
        Serial.printf("CH %02u | %lu reports/s | Total %lu | RSSI ", channel,
                      static_cast<unsigned long>(rate), static_cast<unsigned long>(total));
        if (hasRssi) Serial.printf("%d dBm\n", meanRssi);
        else Serial.println("n/a");
        drawScreen();
    }
    delay(1);
}
