// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6821/mc6821.h"

namespace vitrine::devices {

void Mc6821::reset() {
  ora_ = ddra_ = cra_ = 0;
  orb_ = ddrb_ = crb_ = 0;
  cb2_ = true;
  cb2_fell_ = false;
}

void Mc6821::set_cb2(bool level) {
  if (cb2_ && !level) {
    cb2_fell_ = true;
  }
  cb2_ = level;
}

std::uint8_t Mc6821::read(int reg) const {
  switch (reg & 3) {
  case 0:
    if ((cra_ & 0x04) == 0) {
      return ddra_;
    }
    // the pins: outputs as driven, inputs as held (reading clears CRA's interrupt flags, never set here)
    return static_cast<std::uint8_t>((ora_ & ddra_) | (input_a & ~ddra_));
  case 1: return static_cast<std::uint8_t>(cra_ & 0x3F);
  case 2:
    if ((crb_ & 0x04) == 0) {
      return ddrb_;
    }
    return static_cast<std::uint8_t>((orb_ & ddrb_) | (input_b & ~ddrb_));
  default: return static_cast<std::uint8_t>(crb_ & 0x3F);
  }
}

void Mc6821::write(int reg, std::uint8_t value) {
  switch (reg & 3) {
  case 0:
    if ((cra_ & 0x04) == 0) {
      ddra_ = value;
    } else {
      ora_ = value;
    }
    break;
  case 1: cra_ = static_cast<std::uint8_t>(value & 0x3F); break;
  case 2:
    if ((crb_ & 0x04) == 0) {
      ddrb_ = value;
    } else {
      orb_ = value;
      if ((crb_ & 0x30) == 0x20) {
        // write strobe: CB2 low after the write (a pulse with bit 3 set; until CB1's edge without)
        set_cb2(false);
        if ((crb_ & 0x08) != 0) {
          set_cb2(true);
        }
      }
    }
    break;
  default:
    crb_ = static_cast<std::uint8_t>(value & 0x3F);
    if ((crb_ & 0x30) == 0x30) {
      set_cb2((crb_ & 0x08) != 0);  // manual output: CB2 follows bit 3
    } else if ((crb_ & 0x20) != 0) {
      set_cb2(true);  // (strobe modes rest high; no CB1 edge comes to restore one held low)
    }
    break;
  }
}

void Mc6821::sync_state(emu::StateArchive& ar) {
  ar.section("Mc6821", 1, [&] {
    ar.sync("ora", ora_);
    ar.sync("ddra", ddra_);
    ar.sync("cra", cra_);
    ar.sync("orb", orb_);
    ar.sync("ddrb", ddrb_);
    ar.sync("crb", crb_);
    ar.sync("cb2", cb2_);
    ar.sync("input_a", input_a);
    ar.sync("input_b", input_b);
  });
}

} // namespace vitrine::devices
