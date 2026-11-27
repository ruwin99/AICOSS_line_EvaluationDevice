#include "../../include/UsbDashboardProtocol.h"
#include "../../include/UsbWifiSetup.h"

#include <cassert>
#include <cstdio>

static unsigned feed(UsbStatusCommand& command, const char* bytes) {
    unsigned matches = 0;
    while (*bytes) {
        if (command.read(*bytes++)) ++matches;
    }
    return matches;
}

int main() {
    UsbStatusCommand command;
    assert(feed(command, "garbage\nA3G_STAT") == 0);
    assert(feed(command, "US\r\n") == 1);
    assert(feed(command, "\nA3G_STATUSbad\nA3G_STATUS\nA3G_STATUS\n") == 2);

    WifiCredentials network;
    uint32_t setupId = 0;
    assert(parseUsbWifiSetup("7 4175746f20436172 70617373776f7264", setupId, network));
    assert(setupId == 7 && strcmp(network.ssid,"Auto Car") == 0 && strcmp(network.password,"password") == 0);
    assert(parseUsbWifiSetup("4294967295 ed8ab8eb9e99 -", setupId, network));
    assert(setupId == UINT32_MAX && strlen(network.ssid) == 6 && network.password[0] == '\0');
    assert(!parseUsbWifiSetup("4294967296 41 -", setupId, network));
    assert(!parseUsbWifiSetup("1 4100 -", setupId, network));
    assert(!parseUsbWifiSetup("1 4 -", setupId, network));
    assert(!parseUsbWifiSetup("1 41 31323334353637", setupId, network));
    assert(!parseUsbWifiSetup("1 41 - extra", setupId, network));

    UsbDashboardSnapshot state;
    state.uptimeMs = 30000;
    state.runMs = 29800;
    state.runId = 2;
    state.runState = RunState::Paused;
    state.wifiSetupId = 7;
    state.wifiSetupState = "saved";
    state.activeMs = 560;
    state.totalOutMs = 1850;
    state.track = "OFF_TRACK";
    state.out = true;
    state.side = FrontSide::Right;
    state.raw[LO] = 3850;
    state.raw[LI] = 3960;
    state.raw[RO] = 85;
    state.raw[RI] = 95;
    state.hit[RO] = true;
    state.hit[RI] = true;
    for (unsigned i = 1; i <= 34; ++i) {
        const FrontSide side = i % 2 ? FrontSide::Both : FrontSide::Right;
        state.addExit(i * 5, i * 100, side, i == 34);
    }
    assert(state.eventCount == 34);

    char tiny[4];
    assert(formatUsbDashboard(tiny, sizeof(tiny), 1, 42, state) == 0);
    char json[5120];
    const size_t length = formatUsbDashboard(json, sizeof(json), 1, 42, state);
    assert(length > 0 && json[length - 1] == '\n');
    assert(strstr(json, "\"side\":\"right\",\"active_ms\":560"));
    assert(strstr(json, "\"raw\":[3850,3960,85,95],\"hit\":[false,false,true,true]"));
    assert(strstr(json, "\"seq\":3,\"side\":\"both\""));
    assert(strstr(json, "\"seq\":34,\"side\":\"right\""));
    assert(strstr(json, "\"run_id\":2,\"run_state\":\"PAUSED\""));
    assert(strstr(json, "\"wifi_setup_id\":7,\"wifi_setup_state\":\"saved\""));
    assert(strstr(json, "\"ended_uptime_ms\":3400,\"end_reason\":\"stop\""));
    assert(fwrite(json, 1, length, stdout) == length);
}
