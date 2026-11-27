#include <Arduino.h>
#include <esp_timer.h>

#include "Config.h"
#include "FrontTrackState.h"

#if __has_include("LocalSettings.h")
#include "LocalSettings.h"
#endif
#ifndef A3G_DEFAULT_THRESHOLD
#define A3G_DEFAULT_THRESHOLD 100
#endif
#ifndef A3G_WIFI_SSID
#define A3G_WIFI_SSID ""
#define A3G_WIFI_PASSWORD ""
#endif
#ifndef A3G_SETTINGS_REVISION
#define A3G_SETTINGS_REVISION ""
#endif

#ifdef A3G_USB_DASHBOARD
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "UsbDashboardProtocol.h"
#include "UsbWifiSetup.h"
#endif

namespace {
int whiteLineMaxRaw = A3G_DEFAULT_THRESHOLD;
#ifndef A3G_USB_DASHBOARD
constexpr const char* SENSOR_NAMES[SENSOR_COUNT] = {"LO", "LI", "RO", "RI"};
#endif

struct TestSensor {
    int raw = 0;
#ifndef A3G_USB_DASHBOARD
    bool seen = false;
#endif

    bool detected() const { return raw <= whiteLineMaxRaw; }
};

TestSensor sensors[SENSOR_COUNT];
uint64_t lastSampleAt = 0;
#ifndef A3G_USB_DASHBOARD
FrontAxleDetector track;
constexpr unsigned REPORT_MS = 500;
uint64_t lastReportAt = 0;
#endif

uint64_t nowMs() {
    return static_cast<uint64_t>(esp_timer_get_time()) / 1000;
}

#ifndef A3G_USB_DASHBOARD
const char* state(const TestSensor& sensor) {
    return sensor.detected() ? "DETECTED" : "CLEAR";
}

const char* seenText(const TestSensor& sensor) {
    return sensor.seen ? "YES" : "NO";
}
#endif

const char* phaseText(FrontPhase phase) {
    switch (phase) {
    case FrontPhase::OnTrack: return "ON_TRACK";
    case FrontPhase::AtLine: return "AT_LINE";
    case FrontPhase::Exiting: return "EXITING";
    case FrontPhase::TurningBack: return "TURNING_BACK";
    case FrontPhase::OffTrack: return "OFF_TRACK";
    case FrontPhase::Returning: return "RETURNING";
    case FrontPhase::Unknown: return "UNKNOWN";
    }
    return "UNKNOWN";
}

#ifdef A3G_USB_DASHBOARD
constexpr unsigned USB_PUBLISH_MS = 50;
QueueHandle_t usbStatus = nullptr;
QueueHandle_t settingsQueue = nullptr;
QueueHandle_t runCommands = nullptr;
Preferences preferences;
bool preferencesReady = false;
UsbDashboardSnapshot usbSnapshot;
uint32_t usbBootId = 0;
uint64_t usbLastPublishedAt = 0;
FrontRun run;

int enqueueRunCommand(const char* command) {
    RunAction action;
    if (strcmp(command, "START") == 0) action = RunAction::Start;
    else if (strcmp(command, "PAUSE") == 0) action = RunAction::Pause;
    else if (strcmp(command, "STOP") == 0) action = RunAction::Stop;
    else return 400;
    return xQueueSend(runCommands, &action, 0) == pdTRUE ? 202 : 503;
}

bool setThreshold(const char* value) {
    if (!value || !*value || !preferencesReady) return false;
    char* end = nullptr;
    const long threshold = strtol(value, &end, 10);
    if (*end || threshold < 0 || threshold > 4095) return false;
    const int setting = static_cast<int>(threshold);
    if (preferences.putInt("threshold", setting) != sizeof(int32_t)) return false;
    return xQueueOverwrite(settingsQueue, &setting) == pdTRUE;
}

WifiCredentials savedWifiCredentials() {
    WifiCredentials saved;
    if (preferencesReady && preferences.getBytesLength("wifi") == sizeof(saved)) {
        preferences.getBytes("wifi", &saved, sizeof(saved));
    }
    saved.ssid[sizeof(saved.ssid) - 1] = '\0';
    saved.password[sizeof(saved.password) - 1] = '\0';
    WifiCredentials built;
    snprintf(built.ssid, sizeof(built.ssid), "%s", A3G_WIFI_SSID);
    snprintf(built.password, sizeof(built.password), "%s", A3G_WIFI_PASSWORD);
    if (*built.ssid && preferencesReady && *A3G_SETTINGS_REVISION &&
        preferences.getString("wifi-build", "") != A3G_SETTINGS_REVISION) {
        if (preferences.putBytes("wifi", &built, sizeof(built)) == sizeof(built)) {
            preferences.putString("wifi-build", A3G_SETTINGS_REVISION);
        }
        return built;
    }
    return *saved.ssid ? saved : built;
}

void serveUsb(void*) {
    UsbDashboardSnapshot latest;
    char response[5120];
    WifiCredentials savedWifi = savedWifiCredentials();
    WifiCredentials pendingWifi;
    uint32_t wifiSetupId = 0;
    uint64_t wifiSetupAt = 0;
    bool wifiConfiguring = false;
    const char* wifiSetupState = "idle";
    auto formatStatus = [&]() -> size_t {
        if (xQueuePeek(usbStatus, &latest, 0) != pdTRUE) return 0;
        latest.wifiSetupId = wifiSetupId;
        latest.wifiSetupState = wifiSetupState;
        if (!wifiConfiguring && WiFi.status() == WL_CONNECTED) {
            WiFi.localIP().toString().toCharArray(latest.wifiIp, sizeof(latest.wifiIp));
        }
        return formatUsbDashboard(response, sizeof(response), DEVICE_NUMBER, usbBootId, latest);
    };
    WebServer server(80);
    auto allowBrowser = [&]() {
        server.sendHeader("Access-Control-Allow-Origin", "*");
        server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
        server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
        server.sendHeader("Access-Control-Allow-Private-Network", "true");
    };
    auto preflight = [&]() {
        allowBrowser();
        server.send(204, "text/plain", "");
    };
    server.on("/api/status", HTTP_OPTIONS, preflight);
    server.on("/api/config", HTTP_OPTIONS, preflight);
    server.on("/api/run", HTTP_OPTIONS, preflight);
    server.on("/api/status", HTTP_GET, [&]() {
        allowBrowser();
        const size_t length = formatStatus();
        if (length) server.send(200, "application/json", response);
        else server.send(503, "application/json", "{\"error\":\"waiting for sensor sample\"}");
    });
    server.on("/api/config", HTTP_POST, [&]() {
        allowBrowser();
        const bool accepted = setThreshold(server.arg("threshold").c_str());
        server.send(accepted ? 202 : 400, "application/json", accepted ? "{\"accepted\":true}" : "{\"error\":\"threshold must be 0..4095 and storage available\"}");
    });
    server.on("/api/run", HTTP_POST, [&]() {
        allowBrowser();
        const int status = enqueueRunCommand(server.arg("action").c_str());
        server.send(status, "application/json", status == 202 ? "{\"accepted\":true}" : "{\"accepted\":false}");
    });
    bool serverStarted = false;
    auto connectNetwork = [&](const WifiCredentials& network) {
        WiFi.disconnect(false, false);
        if (!*network.ssid) {
            WiFi.mode(WIFI_OFF);
            return;
        }
        WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(true);
        WiFi.begin(network.ssid, network.password);
        if (!serverStarted) {
            server.begin();
            serverStarted = true;
        }
    };
    WiFi.persistent(false);
    if (*savedWifi.ssid) connectNetwork(savedWifi);
    char line[224];
    size_t used = 0;
    bool overflow = false;
    for (;;) {
        while (Serial.available() > 0) {
            const char byte = static_cast<char>(Serial.read());
            if (byte == '\r') continue;
            if (byte == '\n') {
                line[used] = '\0';
                if (!overflow && strcmp(line, "A3G_STATUS") == 0) {
                    const size_t length = formatStatus();
                    if (length) Serial.write(reinterpret_cast<const uint8_t*>(response), length);
                } else if (!overflow && strncmp(line, "A3G_THRESHOLD ", 14) == 0) {
                    setThreshold(line + 14);
                } else if (!overflow && strncmp(line, "A3G_RUN ", 8) == 0) {
                    enqueueRunCommand(line + 8);
                } else if (!overflow && strncmp(line, "A3G_WIFI ", 9) == 0 && !wifiConfiguring) {
                    uint32_t id = 0;
                    WifiCredentials requested;
                    const bool valid = parseUsbWifiSetup(line + 9, id, requested);
                    if (id) {
                        wifiSetupId = id;
                        wifiSetupState = valid ? "connecting" : "invalid";
                    }
                    if (valid) {
                        pendingWifi = requested;
                        wifiConfiguring = true;
                        wifiSetupAt = nowMs();
                        connectNetwork(pendingWifi);
                    }
                    memset(line, 0, sizeof(line));
                }
                used = 0;
                overflow = false;
            } else if (used < sizeof(line) - 1) {
                line[used++] = byte;
            } else {
                overflow = true;
            }
        }
        if (wifiConfiguring) {
            const uint64_t elapsed = nowMs() - wifiSetupAt;
            if (elapsed >= 500 && WiFi.status() == WL_CONNECTED &&
                WiFi.SSID() == pendingWifi.ssid && WiFi.localIP() != IPAddress(0, 0, 0, 0)) {
                savedWifi = pendingWifi;
                const bool stored = preferencesReady &&
                    preferences.putBytes("wifi", &savedWifi, sizeof(savedWifi)) == sizeof(savedWifi);
                wifiSetupState = stored ? "saved" : "connected";
                wifiConfiguring = false;
                pendingWifi = WifiCredentials{};
            } else if (elapsed >= 18000) {
                wifiSetupState = "failed";
                wifiConfiguring = false;
                pendingWifi = WifiCredentials{};
                connectNetwork(savedWifi);
            }
        }
        if (serverStarted && WiFi.status() == WL_CONNECTED) server.handleClient();
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

void startUsb() {
    preferencesReady = preferences.begin("a3g-front", false);
    if (preferencesReady) {
        const String revision = preferences.getString("revision", "");
        if (strlen(A3G_SETTINGS_REVISION) && revision != A3G_SETTINGS_REVISION) {
            preferences.putInt("threshold", A3G_DEFAULT_THRESHOLD);
            preferences.putString("revision", A3G_SETTINGS_REVISION);
        }
        whiteLineMaxRaw = preferences.getInt("threshold", A3G_DEFAULT_THRESHOLD);
        if (whiteLineMaxRaw < 0 || whiteLineMaxRaw > 4095) whiteLineMaxRaw = 100;
    }
    usbBootId = esp_random();
    usbStatus = xQueueCreate(1, sizeof(UsbDashboardSnapshot));
    settingsQueue = xQueueCreate(1, sizeof(int));
    runCommands = xQueueCreate(8, sizeof(RunAction));
    if (!usbStatus || !settingsQueue || !runCommands ||
        xTaskCreate(serveUsb, "usb-dashboard", 14336, nullptr, 1, nullptr) != pdPASS) {
        if (usbStatus) vQueueDelete(usbStatus);
        if (settingsQueue) vQueueDelete(settingsQueue);
        if (runCommands) vQueueDelete(runCommands);
        usbStatus = nullptr;
        settingsQueue = nullptr;
        runCommands = nullptr;
    }
    Serial.println(usbStatus ? "A3G USB dashboard ready" : "A3G USB dashboard task unavailable");
}

void publishUsb(uint64_t now, bool immediate) {
    if (!usbStatus) return;
    if (!immediate && now - usbLastPublishedAt < USB_PUBLISH_MS) return;
    usbLastPublishedAt = now;
    const auto& track = run.track();
    const FrontPhase phase = track.phase();
    usbSnapshot.uptimeMs = now;
    usbSnapshot.runMs = run.elapsed(now);
    usbSnapshot.runId = run.id();
    usbSnapshot.runState = run.state();
    usbSnapshot.track = phaseText(phase);
    usbSnapshot.out = track.offTrack();
    usbSnapshot.unknown = phase == FrontPhase::Unknown && !usbSnapshot.out;
    usbSnapshot.side = track.currentSide();
    usbSnapshot.activeMs = track.elapsed(usbSnapshot.runMs);
    usbSnapshot.totalOutMs = track.totalOutMs(usbSnapshot.runMs);
    for (unsigned i = 0; i < SENSOR_COUNT; ++i) {
        usbSnapshot.raw[i] = sensors[i].raw;
        usbSnapshot.hit[i] = sensors[i].detected();
    }
    usbSnapshot.threshold = whiteLineMaxRaw;
    xQueueOverwrite(usbStatus, &usbSnapshot);
}
#else
const char* resultText(FrontResult result) {
    switch (result) {
    case FrontResult::None: return "NONE";
    case FrontResult::Touch: return "TOUCH";
    case FrontResult::Exit: return "EXIT";
    case FrontResult::Unknown: return "UNKNOWN";
    }
    return "UNKNOWN";
}
#endif
} // namespace

void setup() {
    Serial.begin(115200);
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);
#ifdef A3G_USB_DASHBOARD
    lastSampleAt = nowMs();
    startUsb();
#else
    Serial.printf("Front test: white line raw <= %d\n", whiteLineMaxRaw);
    for (unsigned i = 0; i < SENSOR_COUNT; ++i) {
        Serial.printf("%s GPIO%u\n", SENSOR_NAMES[i], static_cast<unsigned>(SENSORS[i].pin));
    }
    lastSampleAt = lastReportAt = nowMs();
#endif
}

void loop() {
    const uint64_t now = nowMs();
    if (now - lastSampleAt >= SAMPLE_MS) {
        lastSampleAt = now;
#ifdef A3G_USB_DASHBOARD
        if (settingsQueue) xQueueReceive(settingsQueue, &whiteLineMaxRaw, 0);
#endif
        for (unsigned i = 0; i < SENSOR_COUNT; ++i) {
            TestSensor& sensor = sensors[i];
            sensor.raw = analogRead(SENSORS[i].pin);
#ifndef A3G_USB_DASHBOARD
            sensor.seen = sensor.seen || sensor.detected();
#endif
        }
        const SensorPair left{sensors[LO].detected(), sensors[LI].detected()};
        const SensorPair right{sensors[RO].detected(), sensors[RI].detected()};
#ifdef A3G_USB_DASHBOARD
        RunChange change = RunChange::None;
        RunAction action;
        if (runCommands && xQueueReceive(runCommands, &action, 0) == pdTRUE) {
            change = run.command(action, now);
            if (change == RunChange::Started) usbSnapshot.eventCount = 0;
            if (change == RunChange::StoppedDuringExit) {
                usbSnapshot.addExit(run.track().lastMs(), now, run.track().eventSide(), true);
            }
        }
        const bool returned = run.sample(now, left, right);
        if (returned) usbSnapshot.addExit(run.track().lastMs(), now, run.track().eventSide());
        publishUsb(now, returned || change != RunChange::None);
#else
        track.sample(now, left, right);
#endif
    }

#ifndef A3G_USB_DASHBOARD
    if (now - lastReportAt >= REPORT_MS) {
        lastReportAt = now;
        const FrontPhase phase = track.phase();
        const char* out = track.offTrack() ? "YES" : (phase == FrontPhase::Unknown ? "UNKNOWN" : "NO");
        Serial.printf("track=%s out=%s side=%s", phaseText(phase), out, frontSideName(track.currentSide()));
        for (unsigned i = 0; i < SENSOR_COUNT; ++i) {
            TestSensor& sensor = sensors[i];
            Serial.printf(" | %s=%s (raw=%d seen=%s)", SENSOR_NAMES[i], state(sensor), sensor.raw, seenText(sensor));
            sensor.seen = false;
        }
        Serial.printf(" | now=%.3fs last=%.3fs left_result=%s right_result=%s total_out=%.3fs\n",
                      track.elapsed(now) / 1000.0, track.lastMs() / 1000.0,
                      resultText(track.leftResult()), resultText(track.rightResult()),
                      track.totalOutMs(now) / 1000.0);
    }
#endif
    delay(1);
}
