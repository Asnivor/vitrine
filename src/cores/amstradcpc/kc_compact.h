// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/z8536/z8536.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::cpc {

// What Robotron's KC compact has for the Gate Array's interrupt counter: counter/timer 3 of its CIO (U82536, a Z8536)
// and four flip-flops. Read from the machine's circuit diagram (5KCP 89 0200 Sp, sheet 1), whose part numbers the
// comments give, and its system handbook ("KC compact Systemhandbuch", 2.1.4 and 2.1.6).
//
// The CIO counts the falling edges of HSYNC and gives a pulse every 26. One flip-flop (D25, the lower half) halves
// that, and on each second pulse sets the other (D25, the upper half), which holds /INT: 52 lines. The CPU's
// acknowledge clears both. So the halving flip-flop stands where the top bit of the Gate Array's counter does, but
// the 26 lines beneath it are the CIO's, which only VSYNC sets back, and which a program may set to anything else.
class KcCompactInterrupts {
public:
  devices::Z8536 cio;

  // The machine's /RESET: the CIO has no such pin and runs on until the firmware sets it up again.
  void reset() {
    halved_ = false;
    request_ = false;
  }

  // The CRTC's HSYNC, which PC1 of the CIO has too, at both edges.
  void hsync_rises() {
    vsync_past_ = vsync_second_;
    cio.set_pins(devices::Z8536::Port::C, pins(true));
    watch_counter();
  }
  void hsync_falls(bool vsync) {
    vsync_second_ = vsync_first_;
    if (resynchronising()) {
      clear_halver();
    }
    // the counter's edge, then its trigger (PC2), which D28 raises a gate's delay later
    cio.set_pins(devices::Z8536::Port::C, pins(false));
    watch_counter();
    vsync_first_ = vsync;
    cio.set_pins(devices::Z8536::Port::C, pins(false));
  }

  // Bit 4 of the multifunction register (the Gate Array's RMR) clears the halving flip-flop alone: neither the CIO's
  // 26 lines nor a request already made. (The handbook says that it sets the line counter back, as on a CPC.)
  void write_counter_reset() { clear_halver(); }

  // The Z80 takes the interrupt.
  void acknowledge() {
    request_ = false;
    halved_ = false;
  }

  // One CPU cycle, which is the CIO's clock: only a program that has a counter count the clock needs it.
  void tick() {
    if (cio.clocked_counters()) {
      cio.tick();
      watch_counter();
    }
  }
  // After the CPU wrote to the CIO: a counter's output may have changed.
  void watch_counter() {
    const bool output = (cio.pins(devices::Z8536::Port::C) & 0x01) != 0;
    if (output && !counter_output_ && !resynchronising()) {
      if (halved_) {
        halved_ = false;
        request_ = true;
      } else {
        halved_ = true;
      }
    }
    counter_output_ = output;
  }

  [[nodiscard]] bool requested() const { return request_; }

  void sync_state(emu::StateArchive& ar) {
    ar.section("KcCompactInterrupts", 1, [&] {
      cio.sync_state(ar);
      ar.sync("vsync_first", vsync_first_);
      ar.sync("vsync_second", vsync_second_);
      ar.sync("vsync_past", vsync_past_);
      ar.sync("counter_output", counter_output_);
      ar.sync("halved", halved_);
      ar.sync("request", request_);
    });
  }

private:
  // Port C's inputs: HSYNC, VSYNC as D28 has it, and the gate, which is tied high.
  [[nodiscard]] std::uint8_t pins(bool hsync) const {
    return static_cast<std::uint8_t>(0x09 | (hsync ? 0x02 : 0) | (vsync_first_ ? 0x04 : 0));
  }

  // From the second falling edge of HSYNC in a VSYNC to the next rising one (D34), the halver is held clear.
  [[nodiscard]] bool resynchronising() const { return vsync_second_ && !vsync_past_; }

  // The halver's /Q clocks the request flip-flop: clearing it when it was set asks for an interrupt too, as the Gate
  // Array does at VSYNC with 32 lines or more counted.
  void clear_halver() {
    if (halved_) {
      halved_ = false;
      request_ = true;
    }
  }

  bool vsync_first_ = false;   // D28: VSYNC at HSYNC's falling edge (VSYV)
  bool vsync_second_ = false;  // D29's upper half: VSYV a line later
  bool vsync_past_ = false;    // D29's lower half: that again at HSYNC's rising edge
  bool counter_output_ = false;
  bool halved_ = false;
  bool request_ = false;
};

} // namespace vitrine::cores::cpc
