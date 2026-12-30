// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Mariusz Wojcieszek
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/elwro800.cpp (the memory manager, the ports, the keyboard's matrix)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/elwro.h"

#include <algorithm>

namespace vitrine::cores::zx {

namespace {

// The port PROM looks at the low eight bits of the address, all of them.
constexpr std::uint8_t kPortKeys = 0xFE;        // the Spectrum's; written, the border and the sound
constexpr std::uint8_t kPortPolishKeys = 0x7F;  // the ninth row of keys
constexpr std::uint8_t kPortCursorKeys = 0xFB;  // the tenth
constexpr std::uint8_t kPortJoystick = 0x1F;    // the 8255's port A again, where a Kempston is
constexpr std::uint8_t kPortNetworkData = 0xBE;
constexpr std::uint8_t kPortNetworkControl = 0xBF;
constexpr std::uint8_t kPortPpi = 0xDC;         // to &DF, backwards: &DC the control register, &DF port A
constexpr std::uint8_t kPortDiskStatus = 0xEE;
constexpr std::uint8_t kPortDiskData = 0xEF;
constexpr std::uint8_t kPortDiskControl = 0xF1;
constexpr std::uint8_t kPortMemory = 0xF7;

// Port &F7.
constexpr std::uint8_t kReadStation = 0x10;  // port &FE gives the computer's number in the network
constexpr std::uint8_t kUpperScreen = 0x20;  // the screen at &E000
constexpr std::uint8_t kBootRom = 0x40;      // the boot ROM at &0000, not BASIC's first half
constexpr std::uint8_t kRomsOut = 0x80;      // with the bits before (the table below)

constexpr std::uint16_t kRomSize = 0x2000;   // each of the three
constexpr std::uint16_t kNmiVector = 0x0066;
constexpr std::uint8_t kRst18 = 0xDF;
constexpr std::uint8_t kStationNumber = 1;   // the switches as the teacher's machine has them
constexpr std::uint8_t kNoKey = 0xFF;

constexpr int kPolishRow = 8;
constexpr int kCursorRow = 9;

constexpr Elwro800::ExtraKey kExtraKeys[] = {
    {"Key Colon", 0, 0x20},         {"Key Semi-Colon", 0, 0x80},
    {"Key Minus", 1, 0x20},         {"Key Left Bracket", 1, 0x80},
    {"Key Period", 2, 0x20},        {"Key Comma", 2, 0x80},
    {"Key Slash", 3, 0x20},         {"Key At", 3, 0x80},
    {"Key Delete", 4, 0x20},        {"Key Right Bracket", 4, 0x80},
    {"Key Escape", 5, 0x20},        {"Key Backspace", 5, 0x80},
    {"Key Tab", 6, 0x20},           {"Key Caps Lock", 6, 0x80},
    {"Key Control", 7, 0x20},       {"Key Caret", 7, 0x80},
    {"Key E Ogonek", kPolishRow, 0x01}, {"Key O Acute", kPolishRow, 0x02},
    {"Key S Acute", kPolishRow, 0x04},  {"Key L Stroke", kPolishRow, 0x08},
    {"Key Z Acute", kPolishRow, 0x10},  {"Key N Acute", kPolishRow, 0x20},
    {"Key A Ogonek", kPolishRow, 0x80},
    {"Key Dir", kCursorRow, 0x01},          {"Key Down Cursor", kCursorRow, 0x02},
    {"Key Up Cursor", kCursorRow, 0x04},    {"Key Right Cursor", kCursorRow, 0x08},
    {"Key Left Cursor", kCursorRow, 0x10},  {"Key C Acute", kCursorRow, 0x20},
    {"Key Z Dot", kCursorRow, 0x80},
    // The matrix has seventy places and the keyboard four keys more. These four are contacts beside another key's:
    // BASIC's word for each is the one that the other key gives with the same shifts ("CP/J" is where Sinclair's MOVE
    // was, ALT and 6; ERASE is ALT and 7; LOAD and SAVE are J and S).
    {"Key Dos", 4, 0x10},           {"Key Erase", 4, 0x08},
    {"Key Load", 6, 0x08},          {"Key Save", 1, 0x02},
};

} // namespace

std::span<const Elwro800::ExtraKey> Elwro800::extra_keys() { return kExtraKeys; }

// ---- memory ----

// The three 8K ROMs: BASIC's two halves, then the boot ROM (with the disk's and the network's code).
void Elwro800::init_rom(std::span<const std::uint8_t> image) {
  for (auto& bank : rom) {
    bank.fill(0xFF);
  }
  const auto basic = std::min<std::size_t>(image.size(), rom[0].size());
  std::copy_n(image.begin(), basic, rom[0].begin());
  if (image.size() > rom[0].size()) {
    std::copy_n(image.begin() + static_cast<std::ptrdiff_t>(rom[0].size()),
                std::min<std::size_t>(image.size() - rom[0].size(), kRomSize), rom[1].begin());
  }
  rebuild_memory_map();
}

// The memory PROM's table, for bits 5, 7 and 6 of the port:
//   bit 6    the boot ROM at &0000, else BASIC's first half; with bits 5 and 7 and not 6, RAM
//   &2000    BASIC's second half, but RAM where just one of bits 6 and 7 is set
const std::uint8_t* Elwro800::low_rom(std::uint16_t addr) const {
  const bool boot = (memory_control_ & kBootRom) != 0;
  const bool out = (memory_control_ & kRomsOut) != 0;
  if (addr < kRomSize) {
    if (boot) {
      return &rom[1][addr];
    }
    return out && (memory_control_ & kUpperScreen) != 0 ? nullptr : &rom[0][addr];
  }
  return boot == out ? &rom[0][addr] : nullptr;
}

std::uint8_t Elwro800::read_bus(std::uint16_t addr) {
  if (addr >= 0x4000) {
    return Clone48::read_bus(addr);
  }
  const auto* byte = low_rom(addr);
  return byte != nullptr ? *byte : ram[kLowBank][addr];
}

void Elwro800::write_bus(std::uint16_t addr, std::uint8_t value) {
  if (addr >= 0x4000) {
    Clone48::write_bus(addr, value);
  } else if (low_rom(addr) == nullptr) {
    ram[kLowBank][addr] = value;
  }
}

// CP/M keeps its file control block over the Z80's NMI entry, so with RAM there the hardware answers the fetch from
// &0066 with RST &18.
void Elwro800::trap_trdos(std::uint16_t addr) {
  restart_vector_ = addr == kNmiVector && low_rom(kNmiVector) == nullptr;
}

std::uint8_t Elwro800::read_memory(std::uint16_t addr) {
  if (restart_vector_) [[unlikely]] {
    restart_vector_ = false;
    return kRst18;
  }
  return read_bus(addr);
}

std::uint8_t Elwro800::fetch_screen_memory(std::uint16_t addr) {
  const auto offset = static_cast<std::size_t>(addr & 0x1FFF);
  return (memory_control_ & kUpperScreen) != 0 ? ram[bank_at(3)][0x2000 + offset] : ram[bank_at(1)][offset];
}

void Elwro800::rebuild_memory_map() {
  Clone48::rebuild_memory_map();
  read_map_[0] = nullptr; // (8K pages: read_memory)
  write_map_valid_ = false;
}

// ---- resets ----

void Elwro800::reset_logic() {
  memory_control_ = 0;
  restart_vector_ = false;
  printer_ready_ = false;
  printer_full_ = false;
  strobe_ = true;
  ppi_.reset();
  network_.reset();
  rebuild_memory_map();
}

void Elwro800::reset_line() {
  SpectrumBase::reset_line();
  reset_logic();
}

void Elwro800::hard_reset() {
  Clone48::hard_reset();
  ram[kLowBank].fill(0);
  reset_logic();
}

void Elwro800::soft_reset() {
  Clone48::soft_reset();
  reset_logic();
}

void Elwro800::prepare_for_snapshot() { reset_logic(); }

// ---- the keyboard ----

void Elwro800::press_extended_key(const std::string& name) {
  const auto* key = std::ranges::find(kExtraKeys, std::string_view(name), &ExtraKey::control);
  if (key != std::end(kExtraKeys)) {
    extra_rows_[key->row] = static_cast<std::uint8_t>(extra_rows_[key->row] & ~key->mask);
  } else {
    keyboard_.press_extended(name);
  }
}

std::uint8_t Elwro800::read_keys(std::uint16_t port) {
  input_read_ = true;
  if ((memory_control_ & kReadStation) != 0) {
    return kStationNumber;
  }
  constexpr std::uint8_t kEar = 0x40;
  int result = kNoKey;
  // (A8 to A15 choose rows whichever of the three ports it is, as A7 and A2 do the last two)
  int spectrum = kNoKey;
  (void)keyboard_.read_port(static_cast<std::uint16_t>(port & 0xFF00), spectrum);
  result &= spectrum | 0xE0;
  for (int row = 0; row < kPolishRow; ++row) {
    if ((port & (0x100 << row)) == 0) {
      result &= extra_rows_[static_cast<std::size_t>(row)];
    }
  }
  const auto low = static_cast<std::uint8_t>(port);
  if (low == kPortPolishKeys) {
    result &= extra_rows_[kPolishRow];
  } else if (low == kPortCursorKeys) {
    result &= extra_rows_[kCursorRow];
  }
  int ear = 0;
  (void)tape_->read_port(port, ear);
  return static_cast<std::uint8_t>((result & ~kEar) | (ear & kEar));
}

// ---- ports ----

std::uint8_t Elwro800::read_port(std::uint16_t port) {
  if (std::uint8_t mouse = 0; kempston_mouse_read(port, mouse)) [[unlikely]] {
    return mouse;
  }
  if (std::uint8_t sound = 0; ay_interface_read(port, sound)) [[unlikely]] {
    return sound;
  }
  const auto low = static_cast<std::uint8_t>(port);
  switch (low) {
  case kPortKeys:
  case kPortPolishKeys:
  case kPortCursorKeys: return read_keys(port);
  case kPortJoystick:
  case kPortPpi:
  case kPortPpi + 1:
  case kPortPpi + 2:
  case kPortPpi + 3: return static_cast<std::uint8_t>(ppi_.read((port & 3) ^ 3));
  case kPortNetworkData: return network_.read_data();
  case kPortNetworkControl: return network_.status();
  case kPortDiskStatus:
  case kPortDiskData: {
    int result = 0xFF;
    (void)disk_->read_port(port, result);
    return static_cast<std::uint8_t>(result);
  }
  default: return 0xFF;
  }
}

void Elwro800::write_port(std::uint16_t port, std::uint8_t value) {
  (void)ay_interface_write(port, value);
  switch (static_cast<std::uint8_t>(port)) {
  case kPortKeys:
  case kPortPolishKeys:
  case kPortCursorKeys:
    last_fe = value;
    last_ula_out_byte = value;
    ula_out(static_cast<std::uint16_t>((port & 0xFF00) | kPortKeys), value);
    break;
  case kPortMemory: memory_control_ = value; break;
  case kPortJoystick:
  case kPortPpi:
  case kPortPpi + 1:
  case kPortPpi + 2:
  case kPortPpi + 3: write_ppi((port & 3) ^ 3, value); break;
  case kPortNetworkData: network_.write_data(value); break;
  case kPortNetworkControl: network_.write_control(value); break;
  case kPortDiskStatus:
  case kPortDiskData:
  case kPortDiskControl: (void)disk_->write_port(port, value); break;
  default: break;
  }
}

// ---- the 8255 ----

// The ROM sets port B up as a strobed output (mode 1, control word &95) and lets its interrupt out (&75 sets PC2),
// which is then on PC0: high once the printer has acknowledged the last character.
void Elwro800::write_ppi(int address, std::uint8_t value) {
  constexpr int kControl = 3;
  constexpr std::uint8_t kSetPc2 = 0x05;
  ppi_.write(address, value);
  if (address == kControl) {
    if ((value & 0x80) != 0) {
      printer_ready_ = false;
    } else if ((value & 0x0F) == kSetPc2) {
      printer_ready_ = true;
    }
  }
}

void Elwro800::ppi_port_b_output(int value) {
  printer_byte_ = static_cast<std::uint8_t>(value);
  printer_ready_ = false;
  printer_full_ = true;
}

void Elwro800::ppi_port_c_output(int latch, bool /*lower_out*/, bool upper_out) {
  const bool strobe = !upper_out || (latch & 0x80) != 0;
  if (strobe_ && !strobe && printer_full_ && config_.printer) {
    if (printed_.size() < kPrintedRoom) {
      printed_.push_back(printer_byte_);
    }
    printer_full_ = false;
    printer_ready_ = true; // (it takes a character at once)
  }
  strobe_ = strobe;
}

int Elwro800::ppi_port_a_input() {
  input_read_ = true;
  const auto* joystick = kempston();
  return joystick == nullptr ? 0 : joystick->line();
}

void Elwro800::sync_model_state(emu::StateArchive& ar) {
  ar.section("elwro800", 1, [&] {
    ppi_.sync_state(ar);
    network_.sync_state(ar);
    ar.sync("memory_control", memory_control_);
    ar.sync("restart_vector", restart_vector_);
    ar.sync("printer_ready", printer_ready_);
    ar.sync("printer_full", printer_full_);
    ar.sync("strobe", strobe_);
    ar.sync("printer_byte", printer_byte_);
    ar.sync_array("extra_rows", std::span(extra_rows_));
  });
}

} // namespace vitrine::cores::zx
