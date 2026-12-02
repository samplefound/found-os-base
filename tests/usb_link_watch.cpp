// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Sample Found
// The USB link watch (drivers/usb_link_watch.h): a gadget a computer's port
// never sees is bound again after 5 s, then 10 s, 20 s and every 60 s; never
// for a charger, a sleeping or configured computer, or while something else
// owns the gadget. The far end read from a fake extcon folder, and the link
// state and a plain rebind from a fake configfs gadget and UDC class.
#include "drivers/usb_gadget.h"
#include "drivers/usb_link_watch.h"
#include <cassert>
#include <chrono>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using Clock = UsbLinkWatch::Clock;
using std::chrono::milliseconds;
using std::chrono::seconds;

static std::string slurp(const std::string& path) {
    std::ifstream in(path);
    std::stringstream text; text << in.rdbuf();
    return text.str();
}
static void put(const std::string& path, const std::string& text) { std::ofstream(path) << text; }

// Polls every 500 ms (the service thread's pace) from `start` for `span`; the seconds after `start` of each rebind.
static std::string run(UsbLinkWatch& watch, Clock::time_point start, Clock::duration span, bool computer,
                       const std::string& state, bool allowed = true) {
    std::string at;
    for (auto now = start; now <= start + span; now += milliseconds(500))
        if (watch.poll(now, computer, state, allowed))
            at += std::to_string(std::chrono::duration_cast<milliseconds>(now - start).count() / 1000.0).substr(0, 4) + " ";
    return at;
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const std::string temp = argv[1];
    const auto t0 = Clock::time_point {} + seconds(1000);

    // A computer's port, nothing seen: 5 s, then 10, 20, 60, 60 after each try.
    {
        UsbLinkWatch watch;
        assert(run(watch, t0, seconds(160), true, "not attached") == "5.00 15.0 35.0 95.0 155. ");
        assert(watch.tries() == 5);
        // The computer configures it: the next silence waits 5 s again.
        assert(!watch.poll(t0 + seconds(161), true, "configured", true) && watch.tries() == 0);
        assert(run(watch, t0 + seconds(162), seconds(6), true, "not attached") == "5.00 ");
    }
    // A charger with no computer, a sleeping computer, one that has it, or one mid-enumeration: never.
    for (auto [computer, state] : {std::pair<bool, const char*> {false, "not attached"}, {true, "suspended"},
                                   {true, "configured"}, {true, "default"}, {true, "addressed"}, {true, ""}}) {
        UsbLinkWatch watch;
        assert(run(watch, t0, seconds(600), computer, state).empty());
    }
    // Card lent or Screen Mirror shown: never; once free again, the full 5 s from then.
    {
        UsbLinkWatch watch;
        assert(run(watch, t0, seconds(30), true, "not attached", false).empty());
        assert(run(watch, t0 + seconds(30), seconds(6), true, "not attached") == "5.00 ");
    }
    // Back and forth through "default" (the computer tries) keeps the tries counted: no faster than 10 s.
    {
        UsbLinkWatch watch;
        assert(run(watch, t0, seconds(5), true, "not attached") == "5.00 ");
        assert(!watch.poll(t0 + seconds(6), true, "default", true));
        assert(run(watch, t0 + seconds(7), seconds(12), true, "not attached") == "10.0 ");
        assert(watch.tries() == 2);
    }
    assert(UsbLinkWatch::wait(0) == seconds(5) && UsbLinkWatch::wait(2) == seconds(20) && UsbLinkWatch::wait(9) == seconds(60));

    // The far end, as the PHY's charger detection reads it.
    std::string extcon = temp + "/extcon";
    assert(usb_port(extcon) == UsbPort::Unknown); // No extcon folder
    mkdir(extcon.c_str(), 0700);
    mkdir((extcon + "/extcon0").c_str(), 0700);
    put(extcon + "/extcon0/state", "HDMI=1\n"); // Not a charger detection
    assert(usb_port(extcon) == UsbPort::Unknown);
    mkdir((extcon + "/extcon1").c_str(), 0700);
    auto phy = [&](const char* sdp, const char* cdp, const char* dcp, const char* usb = "0") {
        put(extcon + "/extcon1/state", std::string("USB=") + usb + "\nUSB-HOST=0\nSDP=" + sdp + "\nCDP=" + cdp + "\nDCP=" + dcp +
                                           "\nSLOW-CHARGER=0\n");
        return usb_port(extcon);
    };
    assert(phy("0", "1", "0") == UsbPort::Computer); // The Mac's port, as on the MPC Sample 2026-12-01
    assert(phy("1", "0", "0") == UsbPort::Computer);
    assert(phy("0", "0", "0", "1") == UsbPort::Computer);
    assert(phy("0", "0", "1") == UsbPort::Charger);
    assert(phy("0", "0", "0") == UsbPort::None); // Unplugged

    // The link state and a plain rebind of a fake gadget.
    std::string root = temp + "/usb_gadget", udc_class = temp + "/udc", gadget = root + "/ac50";
    std::string error;
    assert(gadget_link_state(root, udc_class).empty() && !gadget_rebind(error, root) && error == "no USB gadget");
    std::string config = gadget + "/configs/c.1";
    for (auto dir : {root, gadget, gadget + "/functions", gadget + "/functions/ncm.network", gadget + "/functions/uac2.audio",
                     gadget + "/configs", config, udc_class, udc_class + "/fcc00000.usb"})
        mkdir(dir.c_str(), 0700);
    for (auto name : {"uac2.audio", "ncm.network"})
        assert(symlink((gadget + "/functions/" + name).c_str(), (config + "/" + name).c_str()) == 0);
    put(udc_class + "/fcc00000.usb/state", "not attached\n");
    put(gadget + "/UDC", "\n");
    error.clear();
    assert(gadget_link_state(root, udc_class).empty()); // Not bound: no state
    assert(!gadget_rebind(error, root) && error == "the USB gadget is not bound" && slurp(gadget + "/UDC") == "\n");
    put(gadget + "/UDC", "fcc00000.usb\n");
    assert(gadget_link_state(root, udc_class) == "not attached");
    error.clear();
    assert(gadget_rebind(error, root) && error.empty());
    assert(slurp(gadget + "/UDC") == "fcc00000.usb\n"); // Bound again
    for (auto name : {"uac2.audio", "ncm.network"}) { // Its links untouched
        char target[512] {};
        assert(readlink((config + "/" + name).c_str(), target, sizeof target - 1) > 0 &&
               std::string(target) == gadget + "/functions/" + name);
    }
    return 0;
}
