#pragma once

#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "Config.h"
#include "FrontRunState.h"

class UsbStatusCommand {
public:
    bool read(char byte) {
        static const char command[] = "A3G_STATUS";
        if (byte == '\r') return false;
        if (byte == '\n') {
            const bool matched = valid_ && length_ == sizeof(command) - 1;
            length_ = 0;
            valid_ = true;
            return matched;
        }
        if (valid_) {
            if (length_ < sizeof(command) - 1 && byte == command[length_]) {
                ++length_;
            } else {
                valid_ = false;
            }
        }
        return false;
    }

private:
    size_t length_ = 0;
    bool valid_ = true;
};

struct UsbExitEvent {
    uint64_t durationMs;
    uint64_t endedAtMs;
    FrontSide side;
    bool stopped;
};

struct UsbDashboardSnapshot {
    static constexpr uint32_t eventCapacity = 32;
    uint64_t uptimeMs = 0;
    uint64_t runMs = 0;
    uint32_t runId = 0;
    RunState runState = RunState::Idle;
    uint64_t activeMs = 0;
    uint64_t totalOutMs = 0;
    const char* track = "ON_TRACK";
    bool out = false;
    bool unknown = false;
    FrontSide side = FrontSide::Unknown;
    int raw[SENSOR_COUNT]{};
    bool hit[SENSOR_COUNT]{};
    int threshold = 100;
    char wifiIp[16] = "";
    uint32_t wifiSetupId = 0;
    const char* wifiSetupState = "idle";
    uint32_t eventCount = 0;
    UsbExitEvent events[eventCapacity]{};

    void addExit(uint64_t duration, uint64_t endedAt, FrontSide direction, bool stopped = false) {
        events[eventCount % eventCapacity] = {duration, endedAt, direction, stopped};
        ++eventCount;
    }
};

inline size_t formatUsbDashboard(char* body, size_t capacity, unsigned deviceId,
                                 uint32_t bootId, const UsbDashboardSnapshot& s) {
    const int header = snprintf(
        body, capacity,
        "{\"type\":\"a3g_status\",\"device_id\":\"detector-%02u\",\"boot_id\":\"%08" PRIx32
        "\",\"uptime_ms\":%" PRIu64 ",\"run_ms\":%" PRIu64 ",\"run_id\":%" PRIu32
        ",\"run_state\":\"%s\",\"track\":\"%s\",\"out\":%s,"
        "\"side\":\"%s\",\"active_ms\":%" PRIu64 ",\"total_out_ms\":%" PRIu64 ","
        "\"raw\":[%d,%d,%d,%d],\"hit\":[%s,%s,%s,%s],"
        "\"threshold\":%d,\"wifi_ip\":\"%s\",\"wifi_setup_id\":%" PRIu32
        ",\"wifi_setup_state\":\"%s\",\"event_count\":%" PRIu32 ",\"events\":[",
        deviceId, bootId, s.uptimeMs, s.runMs, s.runId, runStateName(s.runState), s.track,
        s.unknown ? "null" : (s.out ? "true" : "false"), frontSideName(s.side),
        s.activeMs, s.totalOutMs, s.raw[LO], s.raw[LI], s.raw[RO], s.raw[RI],
        s.hit[LO] ? "true" : "false", s.hit[LI] ? "true" : "false",
        s.hit[RO] ? "true" : "false", s.hit[RI] ? "true" : "false", s.threshold, s.wifiIp,
        s.wifiSetupId, s.wifiSetupState, s.eventCount);
    if (header < 0 || static_cast<size_t>(header) >= capacity) return 0;
    size_t used = static_cast<size_t>(header);
    const uint32_t count = s.eventCount < s.eventCapacity ? s.eventCount : s.eventCapacity;
    const uint32_t start = s.eventCount - count;
    for (uint32_t i = 0; i < count; ++i) {
        const UsbExitEvent& event = s.events[(start + i) % s.eventCapacity];
        const int length = snprintf(body + used, capacity - used,
                                    "%s{\"seq\":%" PRIu32 ",\"side\":\"%s\",\"duration_ms\":%" PRIu64
                                    ",\"ended_uptime_ms\":%" PRIu64 ",\"end_reason\":\"%s\"}",
                                    i == 0 ? "" : ",", start + i + 1, frontSideName(event.side),
                                    event.durationMs, event.endedAtMs, event.stopped ? "stop" : "return");
        if (length < 0 || static_cast<size_t>(length) >= capacity - used) return 0;
        used += static_cast<size_t>(length);
    }
    if (capacity - used < 4) return 0;
    memcpy(body + used, "]}\n", 4);
    return used + 3;
}
