// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Sample Found
#pragma once
#include <chrono>
#include <string>

// Found OS's USB link watch. On a cold power-on into Found OS a computer can
// lose the MPC while the app starts and not see it come back after the stems
// rebind (drivers/usb_gadget.h): seen 2026-12-01, the Mac lost the MPC 0.7 s
// into the app's start, 4 s before the rebind, with no sign of it on the MPC's
// side. Another rebind, as SD card access makes, brings it back. So while a
// computer's port is at the far end of the cable and the gadget has not been
// seen by it ("not attached"), the service thread binds the gadget again: after
// 5 s, then 10 s, then 20 s, then every 60 s, until a computer configures it.

// What is at the far end of the USB-C cable, as the USB PHY's charger
// detection (BC1.2) last read it, through the PHY's extcon device (on the MPC
// Sample fe8a0000.usb2phy, whose state lists "USB=0", "SDP=0", "CDP=1" ...):
// a computer's port (SDP, CDP, or USB), a charger with no computer (DCP or a
// slow charger), nothing, or Unknown without such a device.
enum class UsbPort { Unknown, None, Computer, Charger };
UsbPort usb_port(const std::string& extcon_root = "/sys/class/extcon");

class UsbLinkWatch {
public:
    using Clock = std::chrono::steady_clock;
    // One pass of the service thread. `computer` while a computer's port is at
    // the far end; `state` the controller's (gadget_link_state()); `allowed`
    // while nothing else owns the gadget (the card at home, no Screen Mirror
    // camera shown). True: bind the gadget again now.
    bool poll(Clock::time_point now, bool computer, const std::string& state, bool allowed);
    // Rebinds asked for since a computer last configured the gadget.
    unsigned tries() const { return count; }
    // How long the gadget waits unseen before try `n` (0 the first).
    static Clock::duration wait(unsigned n);
private:
    bool waiting = false;
    Clock::time_point since {};
    unsigned count = 0;
};
