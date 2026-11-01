// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/printer/cbm_serial_printer/cbm_serial_printer.h"

namespace vitrine::devices {

namespace {
constexpr std::uint16_t kEoiWait = 200;  // us without CLK after "ready for data": the talker's EOI
constexpr std::uint16_t kEoiAck = 60;    // us DATA is pulled to acknowledge it
} // namespace

CbmSerialPrinter::CbmSerialPrinter(int device) : device_(device) {
  printed_.reserve(kPrintedRoom);
}

void CbmSerialPrinter::power_on() {
  phase_ = Phase::Idle;
  pull_data_ = false;
  atn_ = clk_ = seen_clk_ = eoi_ = listening_ = printing_ = false;
  shift_ = bits_ = 0;
  timer_ = 0;
}

void CbmSerialPrinter::tick(bool atn, bool clk, bool data) {
  const bool clk_was = clk_;
  clk_ = clk;
  if (atn != atn_) {
    atn_ = atn;
    if (atn) {
      // every device answers ATN: DATA pulled, and the bytes that follow are commands
      phase_ = Phase::Ready;
      pull_data_ = true;
      seen_clk_ = clk;
      eoi_ = false;
      return;
    }
    // ATN released: the addressed listener keeps hold of DATA for the data bytes; the rest let go
    if (listening_) {
      if (phase_ != Phase::Ready) {
        phase_ = Phase::Ready;
        pull_data_ = true;
        seen_clk_ = clk;
      }
    } else {
      phase_ = Phase::Idle;
      pull_data_ = false;
    }
    eoi_ = false;
  }

  switch (phase_) {
  case Phase::Idle:
    break;
  case Phase::Ready:
    if (clk) {
      seen_clk_ = true;
    } else if (seen_clk_) {
      // the talker is ready to send: so is the listener
      phase_ = Phase::Data;
      pull_data_ = false;
      timer_ = 0;
    }
    break;
  case Phase::Data:
    if (clk) {
      phase_ = Phase::Bits;
      shift_ = bits_ = 0;
    } else if (!eoi_ && ++timer_ >= kEoiWait) {
      phase_ = Phase::EoiAck;
      pull_data_ = true;
      eoi_ = true;
      timer_ = 0;
    }
    break;
  case Phase::EoiAck:
    if (++timer_ >= kEoiAck) {
      phase_ = Phase::Data;
      pull_data_ = false;
    }
    break;
  case Phase::Bits:
    if (clk_was && !clk) {
      // a bit is valid while CLK is released: released DATA is 1
      shift_ = static_cast<std::uint8_t>(shift_ >> 1 | (data ? 0 : 0x80));
      if (++bits_ == 8) {
        phase_ = Phase::Accept;
      }
    }
    break;
  case Phase::Accept:
    if (clk) {
      pull_data_ = true;
      phase_ = Phase::Ready;
      seen_clk_ = true;
      byte_done(shift_);
      eoi_ = false;
    }
    break;
  }
}

void CbmSerialPrinter::byte_done(std::uint8_t value) {
  if (atn_) {
    const int dev = value & 0x1F;
    switch (value & 0xE0) {
    case 0x20:  // LISTEN, or UNLISTEN (0x3F)
      if (value == 0x3F) {
        listening_ = printing_ = false;
      } else {
        // with no secondary address (OPEN 4,4 sends none) the data follows the LISTEN
        listening_ = printing_ = dev == device_;
      }
      break;
    case 0x40:  // TALK or UNTALK: a printer never talks, but a talker is not a listener
      if (value != 0x5F) {
        listening_ = printing_ = false;
      }
      break;
    case 0x60:  // DATA on a channel
      printing_ = listening_;
      break;
    case 0xE0:  // CLOSE or OPEN (a file name follows, not printed)
      printing_ = false;
      break;
    default:
      break;
    }
    return;
  }
  if (listening_ && printing_ && printed_.size() < kPrintedRoom) {
    printed_.push_back(value);
  }
}

void CbmSerialPrinter::sync_state(emu::StateArchive& ar) {
  ar.section("CbmSerialPrinter", 1, [&] {
    ar.sync("phase", phase_);
    ar.sync("pull_data", pull_data_);
    ar.sync("atn", atn_);
    ar.sync("clk", clk_);
    ar.sync("seen_clk", seen_clk_);
    ar.sync("eoi", eoi_);
    ar.sync("listening", listening_);
    ar.sync("printing", printing_);
    ar.sync("shift", shift_);
    ar.sync("bits", bits_);
    ar.sync("timer", timer_);
  });
}

} // namespace vitrine::devices
