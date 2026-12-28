// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/next/specnext_multiface.cpp and .h
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::specnext {

// The Next's Multiface: 8K of ROM and 8K of RAM that come into the lowest 16K for its NMI, and by its ports as long as
// it hasn't been hidden. Register &0A makes it a Multiface 3, 128 (two versions of the ports) or One.
class Multiface {
public:
  static constexpr int kPlus3 = 0;
  static constexpr int kOne = 3;

  void reset() {
    active_ = false;
    hidden_ = true;
    in_ = false;
  }
  void set_type(int type) { type_ = type; }
  [[nodiscard]] int type() const { return type_; }

  // The low halves of the ports that bring it in and send it out.
  [[nodiscard]] int port_in() const { return type_ >= 2 ? 0x9F : type_ == 1 ? 0xBF : 0x3F; }
  [[nodiscard]] int port_out() const { return type_ >= 2 ? 0x1F : type_ == 1 ? 0x3F : 0xBF; }

  // The red button.
  void press() {
    if (!active_) {
      hidden_ = false;
      active_ = true;
    }
  }
  // The CPU fetches from &0066.
  void fetch_nmi() { in_ = in_ || active_; }
  void leave() { // RETN
    active_ = false;
    in_ = false;
  }
  void read_port(int low) {
    if (low == port_out()) {
      in_ = false;
      active_ = active_ && type_ != kPlus3;
    } else if (low == port_in()) {
      in_ = !hidden_now();
    }
  }
  void write_port(int low) {
    if (low == port_in() || low == port_out()) {
      active_ = false;
      hidden_ = hidden_ || low == (type_ == kPlus3 ? port_in() : port_out());
    }
  }

  [[nodiscard]] bool in() const { return in_; }
  // Whether reading port_in() gives the paging ports' values.
  [[nodiscard]] bool answers() const { return !hidden_now() && type_ != kOne; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("multiface", 1, [&] {
      archive.sync("type", type_);
      archive.sync("active", active_);
      archive.sync("hidden", hidden_);
      archive.sync("in", in_);
    });
  }

private:
  [[nodiscard]] bool hidden_now() const { return hidden_ && type_ != kOne; }

  int type_ = kPlus3;
  bool active_ = false; // from its button to its RETN
  bool hidden_ = true;
  bool in_ = false;
};

} // namespace vitrine::cores::specnext
