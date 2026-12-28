// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2004-2019 Gergely Szasz, Philip Kendall
// Copyright (C) 2015 Stuart Brady
// Copyright (C) 2026 Vitrine contributors
// Derived from: Fuse @ be08653c4b
//               peripherals/if1.c (the Interface 1's paging, its ULA's ports and the Microdrives), GPL-2.0-or-later

#include "cores/zxspectrum/hardware/interface1.h"

#include <algorithm>

namespace vitrine::cores::zx {

// ---- the cartridge ----

MicrodriveCartridge MicrodriveCartridge::from_mdr(std::span<const std::uint8_t> image) {
  const auto blocks = image.size() / kBlockLength;
  const auto extra = image.size() % kBlockLength;
  if (blocks < kMinBlocks || blocks > kMaxBlocks || extra > 1) {
    throw std::runtime_error("not a Microdrive cartridge image (an MDR is 10 to 254 blocks of 543 bytes, then a "
                             "write-protect byte)");
  }
  MicrodriveCartridge c;
  c.blocks_ = static_cast<int>(blocks);
  c.data_.assign(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(blocks * kBlockLength));
  c.write_protected_ = extra == 1 && image[blocks * kBlockLength] != 0;
  c.pristine_ = std::make_shared<const std::vector<std::uint8_t>>(c.data_);
  return c;
}

std::vector<std::uint8_t> MicrodriveCartridge::to_mdr() const {
  auto out = data_;
  out.push_back(write_protected_ ? 1 : 0);
  return out;
}

void MicrodriveCartridge::sync_writes(emu::StateArchive& ar) {
  ar.section("MicrodriveCartridge", 1, [&] {
    ar.sync("dirty", dirty_);
    if (!dirty_) {
      if (ar.is_reading() && pristine_) {
        data_ = *pristine_;
      }
      return;
    }
    ar.sync_vector("data", data_);
    if (ar.is_reading() && data_.size() != static_cast<std::size_t>(length())) {
      throw emu::StateError("this state's Microdrive cartridge is a different length");
    }
  });
}

// ---- the interface ----

Interface1::Interface1(std::vector<std::uint8_t> rom, bool printer, bool ice_felix)
    : rom_(std::move(rom)), ice_felix_(ice_felix), printer_(printer) {
  printed_.reserve(32768);
  if (rom_.size() != 0x2000 && rom_.size() != 0x4000) {
    throw std::runtime_error("the Interface 1 ROM is 8K (or 16K)");
  }
  reset();
}

void Interface1::reset() {
  paged_ = false;
  unpage_after_fetch_ = false;
  comms_clk_ = false;
  for (auto& d : drives_) {
    d.head_pos = 0;
    d.motor_on = false;
    d.gap = 15;
    d.sync = 15;
    d.transferred = 0;
  }
}

void Interface1::insert(int drive, std::shared_ptr<MicrodriveCartridge> cartridge) {
  auto& d = drives_[static_cast<std::size_t>(drive)];
  d.cartridge = std::move(cartridge);
  d.head_pos = 0;
  d.transferred = 0;
  d.preamble.fill(0);
  if (d.cartridge) {
    // (taken as formatted: each block's header and record have their preambles)
    for (int i = 0; i < d.cartridge->blocks(); ++i) {
      d.preamble[static_cast<std::size_t>(i)] = kSyncOk;
      d.preamble[static_cast<std::size_t>(256 + i)] = kSyncOk;
    }
  }
}

bool Interface1::any_motor() const {
  return std::any_of(drives_.begin(), drives_.end(), [](const Drive& d) { return d.motor_on; });
}

int Interface1::preamble_index(const Drive& d) const {
  return d.head_pos / MicrodriveCartridge::kBlockLength + (d.max_bytes == MicrodriveCartridge::kHeaderLength ? 0 : 256);
}

void Interface1::advance(Drive& d) {
  if (++d.head_pos >= d.cartridge->length()) {
    d.head_pos = 0;
  }
}

// The head to the start of the next header or record (a block's first byte, or its 16th), ready for the next
// transfer: up to 15 bytes of header, or 528 of record (its descriptor, data and checksum).
void Interface1::restart() {
  for (auto& d : drives_) {
    if (d.cartridge) {
      while (d.head_pos % MicrodriveCartridge::kBlockLength != 0 &&
             d.head_pos % MicrodriveCartridge::kBlockLength != MicrodriveCartridge::kHeaderLength) {
        advance(d);
      }
    }
    d.transferred = 0;
    d.max_bytes = d.head_pos % MicrodriveCartridge::kBlockLength == 0
                      ? MicrodriveCartridge::kHeaderLength
                      : MicrodriveCartridge::kHeaderLength + MicrodriveCartridge::kDataLength + 1;
  }
}

std::uint8_t Interface1::mdr_in() {
  std::uint8_t ret = 0xFF;
  for (auto& d : drives_) {
    if (d.motor_on && d.cartridge) {
      if (d.transferred < d.max_bytes) {
        d.last = d.cartridge->at(d.head_pos);
        advance(d);
      }
      ++d.transferred;
      ret &= d.last;
    }
  }
  return ret;
}

std::uint8_t Interface1::control_in() {
  std::uint8_t ret = 0xFF;
  for (auto& d : drives_) {
    if (d.motor_on && d.cartridge) {
      if (d.preamble[static_cast<std::size_t>(preamble_index(d))] == kSyncOk) {  // formatted
        if (d.gap != 0) {
          --d.gap;  // the gap: GAP and SYNC high
        } else {
          ret &= 0xF9;  // GAP and SYNC low
          if (d.sync != 0) {
            --d.sync;
          } else {
            d.gap = 15;
            d.sync = 15;
          }
        }
      }
      if (d.cartridge->write_protected()) {
        ret &= 0xFE;
      }
    }
  }
  if (!printer_) {
    ret &= 0xF7;  // DTR low: nothing on the RS232 port (a printer holds it high: ready)
  }
  ret &= 0xEF;  // BUSY low (the network: no one else on it)
  restart();
  return ret;
}

void Interface1::mdr_out(std::uint8_t value) {
  for (auto& d : drives_) {
    if (!d.motor_on || !d.cartridge) {
      continue;
    }
    auto& pre = d.preamble[static_cast<std::size_t>(preamble_index(d))];
    // the preamble (ten &00s, two &FFs) before the bytes themselves: a header or record so begun is formatted
    if (d.transferred == 0 && value == 0x00) {
      pre = 1;
    } else if (d.transferred > 0 && d.transferred < 10 && value == 0x00) {
      ++pre;
    } else if (d.transferred > 9 && d.transferred < 12 && value == 0xFF) {
      ++pre;
    } else if (d.transferred == 12 && pre == 12) {
      pre = kSyncOk;
    }
    if (d.transferred > 11 && d.transferred < d.max_bytes + 12) {
      if (!d.cartridge->write_protected()) {
        d.cartridge->set(d.head_pos, value);
      }
      advance(d);
    }
    ++d.transferred;
  }
}

void Interface1::control_out(std::uint8_t value) {
  const bool clk = (value & 0x02) != 0;
  if (!clk && comms_clk_) {  // COMMS CLK falling: the motors' shift register steps
    for (int m = kDrives - 1; m > 0; --m) {
      drives_[static_cast<std::size_t>(m)].motor_on = drives_[static_cast<std::size_t>(m - 1)].motor_on;
    }
    drives_[0].motor_on = (value & 0x01) == 0;
  }
  comms_clk_ = clk;
  if ((value & 0x01) != 0 && !comms_data_) {
    rs232_count_ = 0;  // COMMS DATA up: the RS232 selected, a byte starts afresh
    rs232_data_ = 0;
  }
  comms_data_ = (value & 0x01) != 0;
  cts_ = (value & 0x10) != 0;
  restart();
}

std::uint8_t Interface1::read_port(std::uint16_t port) {
  if (ice_felix_) {
    return read_hc_port(port);
  }
  switch (port & 0x18) {
  case 0x00: return mdr_in();
  case 0x08: return control_in();
  case 0x10:
    restart();
    return 0x7E;  // the RS232's TX and the network idle (both low)
  default: return 0xFF;
  }
}

void Interface1::write_port(std::uint16_t port, std::uint8_t value) {
  if (ice_felix_) {
    write_hc_port(port, value);
    return;
  }
  switch (port & 0x18) {
  case 0x00: mdr_out(value); break;
  case 0x08: control_out(value); break;
  case 0x10:
    if (comms_data_ && printer_) {
      rs232_out((value & 0x01) != 0);
    }
    restart();  // (the network: no one listening)
    break;
  default: break;
  }
}

// ICE Felix's: &F7 the lines (bit 7 the RS232's, bit 0 the network's) and &EF the state of the RS232 (bit 3 DTR); at
// &E7 both.
std::uint8_t Interface1::read_hc_port(std::uint16_t port) const {
  std::uint8_t value = 0xFF;
  if ((port & 0x08) == 0) {
    value &= 0x7E;
  }
  if ((port & 0x10) == 0 && !printer_) {
    value &= 0xF7;
  }
  return value;
}

void Interface1::write_hc_port(std::uint16_t port, std::uint8_t value) {
  if ((port & 0x10) == 0) {
    const bool serial = (value & 0x01) != 0;
    if (serial && !comms_data_) {
      rs232_count_ = 0;
      rs232_data_ = 0;
    }
    comms_data_ = serial;
    cts_ = (value & 0x10) != 0;
  } else if (comms_data_ && printer_) {
    rs232_out((value & 0x01) != 0);
  }
}

// Fuse's port_net_out framing, one OUT a bit: the line low to begin, high for the start bit (with CTS low), eight
// data bits (inverted, least significant first), then low, low and high; anything else drops the byte.
void Interface1::rs232_out(bool line) {
  int& n = rs232_count_;
  if (n == 0) {
    if (!line) {
      n = 1;
    }
  } else if (n == 1) {
    n = cts_ || !line ? -1 : 2;
  } else if (n >= 2 && n <= 9) {
    rs232_data_ = static_cast<std::uint8_t>((rs232_data_ >> 1) | (line ? 0 : 0x80));
    ++n;
  } else if (n >= 10 && n <= 11) {
    n = line ? -1 : n + 1;
  } else if (n == 12) {
    if (line) {
      if (printed_.size() < printed_.capacity()) {
        printed_.push_back(rs232_data_);
      }
      n = 0;
    } else {
      n = -1;
    }
  }
  if (n == -1) {
    n = 0;  // badly framed: dropped
  }
}

void Interface1::sync_state(emu::StateArchive& ar) {
  ar.section("Interface1", 1, [&] {
    if (ice_felix_) {
      ar.sync_array("ram", std::span(ram_));
    }
    ar.sync("paged", paged_);
    ar.sync("unpage_after_fetch", unpage_after_fetch_);
    ar.sync("comms_clk", comms_clk_);
    ar.sync("comms_data", comms_data_);
    ar.sync("cts", cts_);
    ar.sync("rs232_count", rs232_count_);
    ar.sync("rs232_data", rs232_data_);
    for (auto& d : drives_) {
      ar.sync("motor_on", d.motor_on);
      ar.sync("head_pos", d.head_pos);
      ar.sync("transferred", d.transferred);
      ar.sync("max_bytes", d.max_bytes);
      ar.sync("last", d.last);
      ar.sync("gap", d.gap);
      ar.sync("sync", d.sync);
      ar.sync_array("preamble", std::span(d.preamble));
      if (ar.is_reading() && d.cartridge && d.head_pos >= d.cartridge->length()) {
        throw emu::StateError("this state's Microdrive head is past the cartridge's end");
      }
    }
  });
}

} // namespace vitrine::cores::zx
