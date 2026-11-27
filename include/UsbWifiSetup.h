#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

struct WifiCredentials {
    char ssid[33]{};
    char password[65]{};
};

inline int hexDigit(char value) {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

inline bool decodeWifiField(const char* hex, size_t length, char* output, size_t capacity) {
    if (!length || length % 2 || length / 2 >= capacity) return false;
    for (size_t i = 0; i < length; i += 2) {
        const int high = hexDigit(hex[i]);
        const int low = hexDigit(hex[i + 1]);
        if (high < 0 || low < 0 || high * 16 + low < 32) return false;
        output[i / 2] = static_cast<char>(high * 16 + low);
    }
    output[length / 2] = '\0';
    return true;
}

inline bool parseUsbWifiSetup(const char* command, uint32_t& id, WifiCredentials& credentials) {
    const char* ssid = strchr(command, ' ');
    if (!ssid || ssid == command || ssid - command > 10) return false;
    uint64_t number = 0;
    for (const char* digit = command; digit < ssid; ++digit) {
        if (*digit < '0' || *digit > '9') return false;
        number = number * 10 + static_cast<unsigned>(*digit - '0');
    }
    if (!number || number > UINT32_MAX) return false;
    id = static_cast<uint32_t>(number);
    ++ssid;
    const char* password = strchr(ssid, ' ');
    if (!password || !decodeWifiField(ssid, password - ssid, credentials.ssid, sizeof(credentials.ssid))) return false;
    ++password;
    if (strcmp(password, "-") == 0) {
        credentials.password[0] = '\0';
        return true;
    }
    if (!decodeWifiField(password, strlen(password), credentials.password, sizeof(credentials.password))) return false;
    const size_t length = strlen(credentials.password);
    if (length < 8) return false;
    if (length == 64) {
        for (size_t i = 0; i < length; ++i) {
            if (hexDigit(credentials.password[i]) < 0) return false;
        }
    }
    return true;
}
