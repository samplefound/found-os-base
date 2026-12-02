// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Sample Found
#include "drivers/usb_link_watch.h"
#include <dirent.h>
#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

UsbPort usb_port(const std::string& extcon_root) {
    std::vector<std::string> devices;
    if (DIR* dir = opendir(extcon_root.c_str())) {
        while (dirent* entry = readdir(dir))
            if (entry->d_name[0] != '.') devices.emplace_back(entry->d_name);
        closedir(dir);
    }
    std::sort(devices.begin(), devices.end());
    // The first device that reports a charger detection (an HDMI or jack extcon has no SDP line).
    for (const auto& device : devices) {
        std::ifstream state(extcon_root + "/" + device + "/state");
        bool detects = false, computer = false, charger = false;
        for (std::string line; std::getline(state, line);) {
            auto equals = line.find('=');
            if (equals == std::string::npos) continue;
            std::string cable = line.substr(0, equals);
            bool on = line.substr(equals + 1) == "1";
            if (cable == "SDP" || cable == "CDP") detects = true;
            if (on && (cable == "SDP" || cable == "CDP" || cable == "USB")) computer = true;
            if (on && (cable == "DCP" || cable == "SLOW-CHARGER")) charger = true;
        }
        if (detects) return computer ? UsbPort::Computer : charger ? UsbPort::Charger : UsbPort::None;
    }
    return UsbPort::Unknown;
}

UsbLinkWatch::Clock::duration UsbLinkWatch::wait(unsigned n) {
    static constexpr unsigned seconds[] = {5, 10, 20, 60};
    return std::chrono::seconds(seconds[std::min(n, 3u)]);
}

bool UsbLinkWatch::poll(Clock::time_point now, bool computer, const std::string& state, bool allowed) {
    // A computer that configured the gadget (or put it to sleep), or no computer at all: the next silence starts over.
    if (!computer || state == "configured" || state == "suspended") count = 0;
    if (!computer || !allowed || state != "not attached") { waiting = false; return false; }
    if (!waiting) { waiting = true; since = now; return false; }
    if (now - since < wait(count)) return false;
    ++count;
    since = now;
    return true;
}
