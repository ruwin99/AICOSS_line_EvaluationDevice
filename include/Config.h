#pragma once

#include <stdint.h>

// One-based ID. Use 1, 2 and 3 for the three Detectors.
constexpr unsigned DEVICE_NUMBER = 1;
constexpr char WIFI_SSID[] = "";
constexpr char WIFI_PASSWORD[] = "";
constexpr char TELEMETRY_URL[] = ""; // e.g. http://192.168.0.20:8000/api/v1/telemetry

constexpr unsigned SAMPLE_MS = 2;
constexpr unsigned CROSSING_GAP_MS = 120;
constexpr unsigned TELEMETRY_MS = 200;

struct SensorConfig {
    uint8_t pin;
    int floor;
    int tape;
};

enum SensorIndex { LO, LI, RO, RI, SENSOR_COUNT };

// Replace each pair of zeros with its measured raw ADC values.
constexpr SensorConfig SENSORS[SENSOR_COUNT] = {
    {32, 0, 0}, // LO: left front outer
    {33, 0, 0}, // LI: left front inner
    {34, 0, 0}, // RO: right front outer
    {35, 0, 0}, // RI: right front inner
};
