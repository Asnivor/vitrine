// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6821/mc6821.h"

namespace vitrine::devices {

void Mc6821::reset() {
  ora_ = ddra_ = cra_ = 0;
  orb_ = ddrb_ = crb_ = 0;
  ca2_ = true;
  cb2_ = true;
  cb2_fell_ = false;
}

void Mc6821::set_cb2(bool level) {
  if (cb2_ && !level) {
    cb2_fell_ = true;
  }
  cb2_ = level;
}

void Mc6821::update_ca2() {
  if ((cra_ & 0x30) == 0x30) {
    ca2_ = (cra_ & 0x08) != 0;  // manual output: CA2 follows bit 3
  } else {
    ca2_ = true;  // an input (or the read strobe's resting level): pulled high
  }
}

void Mc6821::set_ca1(bool level) {
  if (level != ca1_ && level == ((cra_ & 0x02) != 0)) {
    cra_ |= 0x80;
  }
  ca1_ = level;
}

void Mc6821::set_cb1(bool level) {
  if (level != cb1_ && level == ((crb_ & 0x02) != 0)) {
    crb_ |= 0x80;
    if ((crb_ & 0x38) == 0x20) {
      set_cb2(true);  // a write strobe held low until CB1's active edge
    }
  }
  cb1_ = level;
}

std::uint8_t Mc6821::read(int reg) const {
  switch (reg & 3) {
  case 0:
    if ((cra_ & 0x04) == 0) {
      return ddra_;
    }
    // the pins: outputs as driven, inputs as held
    return static_cast<std::uint8_t>((ora_ & ddra_) | (input_a & ~ddra_));
  case 1: return cra_;
  case 2:
    if ((crb_ & 0x04) == 0) {
      return ddrb_;
    }
    return static_cast<std::uint8_t>((orb_ & ddrb_) | (input_b & ~ddrb_));
  default: return crb_;
  }
}

std::uint8_t Mc6821::read_access(int reg) {
  const std::uint8_t v = read(reg);
  if ((reg & 3) == 0 && (cra_ & 0x04) != 0) {
    cra_ = static_cast<std::uint8_t>(cra_ & 0x3F);
  } else if ((reg & 3) == 2 && (crb_ & 0x04) != 0) {
    crb_ = static_cast<std::uint8_t>(crb_ & 0x3F);
  }
  return v;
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
  case 1: {
    cra_ = static_cast<std::uint8_t>((cra_ & 0xC0) | (value & 0x3F));
    const int mode = (value >> 3) & 7;  // bits 5-3: CA2's mode
    if (mode >= 4) {
      cra_ = static_cast<std::uint8_t>(cra_ & ~0x40);  // an output mode clears the CA2 flag
      if (mode == 6) {
        ca2_pending_ = true;  // driven low
      } else if (mode == 5) {
        ca2_pending_ = false;  // the pulse mode cancels it
      }
    } else {
      if ((mode & 2) != 0 && ca2_pending_) {
        cra_ |= 0x40;  // an input mode for a rising edge: the line's rise is seen
      }
      ca2_pending_ = false;
    }
    update_ca2();
    break;
  }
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
  default: {
    crb_ = static_cast<std::uint8_t>((crb_ & 0xC0) | (value & 0x3F));
    const int mode = (value >> 3) & 7;
    if (mode >= 4) {
      crb_ = static_cast<std::uint8_t>(crb_ & ~0x40);
      if (mode == 6) {
        cb2_low_ = true;
        cb2_pending_ = false;
      } else if (mode == 7) {
        if (cb2_low_) {
          cb2_pending_ = true;
        }
        cb2_low_ = false;
      } else if (mode == 5) {
        cb2_low_ = cb2_pending_ = false;
      }
    } else {
      if (cb2_pending_) {
        crb_ |= 0x40;
      }
      cb2_low_ = cb2_pending_ = false;
    }
    if ((crb_ & 0x30) == 0x30) {
      set_cb2((crb_ & 0x08) != 0);  // manual output: CB2 follows bit 3
    } else if ((crb_ & 0x20) != 0) {
      set_cb2(true);  // (strobe modes rest high)
    }
    break;
  }
  }
}

void Mc6821::sync_state(emu::StateArchive& ar) {
  ar.section("Mc6821", 2, [&] {
    ar.sync("ora", ora_);
    ar.sync("ddra", ddra_);
    ar.sync("cra", cra_);
    ar.sync("orb", orb_);
    ar.sync("ddrb", ddrb_);
    ar.sync("crb", crb_);
    ar.sync("cb2", cb2_);
    ar.sync("input_a", input_a);
    ar.sync("input_b", input_b);
    if (ar.section_version() >= 2) {
      ar.sync("ca1", ca1_);
      ar.sync("cb1", cb1_);
      ar.sync("ca2", ca2_);
      ar.sync("ca2_pending", ca2_pending_);
      ar.sync("cb2_low", cb2_low_);
      ar.sync("cb2_pending", cb2_pending_);
    } else if (ar.is_reading()) {
      ca1_ = cb1_ = true;
      update_ca2();
    }
  });
}

} // namespace vitrine::devices
