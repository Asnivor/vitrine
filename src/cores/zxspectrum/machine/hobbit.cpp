// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: ajfa
// Derived from: a MAME driver for the Hobbit @ db241df3f0,
//               src/mame/sinclair/hobbit.cpp, by ajfa (THIRD-PARTY-NOTICES.md)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/hobbit.h"

#include <algorithm>
#include <bit>
#include <string_view>

namespace vitrine::cores::zx {

namespace {

constexpr std::uint8_t kPortRow = 0x05;
constexpr std::uint8_t kPortBorder = 0x06;
constexpr std::uint8_t kPortSystem = 0x0F;
constexpr std::uint8_t kPortNetworkData = 0x34;
constexpr std::uint8_t kPortNetworkControl = 0x35;

// Port &0F.
constexpr std::uint8_t kConfigurationBits = 0x07;
constexpr std::uint8_t kMaskKeyNmi = 0x08;
constexpr std::uint8_t kExtraKeysNmi = 0x10;  // (it wins over the bit before)
constexpr std::uint8_t kMaskPortNmi = 0x20;   // reading port &FE raises no NMI
constexpr std::uint8_t kKeyScanOff = 0x40;
constexpr std::uint8_t kHardwareSwitching = 0x80;

constexpr std::uint16_t kNmiEntry = 0x0066;
constexpr std::uint16_t kShadowReturn = 0x0063;  // the shadow system's RETN
constexpr std::uint8_t kKeyDown = 0x80;
constexpr std::uint8_t kFirstExtraKey = 0x3E;
constexpr int kScansPerSecond = 100;
constexpr int kRetraceLines = 16;
constexpr std::uint8_t kRetraceBit = 0x20;  // of port &FE, low in the vertical retrace

// The opcode fetches from the BASIC ROM that raise the NMI (the table at &1EE4 of the shadow ROM has the address after
// each).
constexpr std::array<std::uint16_t, 28> kTraps{0x1B40, 0x09F7, 0x31FA, 0x3221, 0x2570, 0x257C, 0x3031,
                                               0x2D30, 0x1909, 0x0F8B, 0x0EAD, 0x17F5, 0x1847, 0x1296,
                                               0x0C0A, 0x0B80, 0x10C5, 0x1041, 0x1869, 0x18B4, 0x0008,
                                               0x089F, 0x0976, 0x12AC, 0x34BA, 0x0CB2, 0x1027, 0x0FEB};

// The keys round the Spectrum's forty, with their codes (the programmer's manual, table A.5).
struct ExtraKey {
  std::string_view control;
  std::uint8_t code;
};
constexpr ExtraKey kExtraKeys[] = {
    {"Key Out", 0x3E},           {"Key Edit", 0x41},          {"Key Hash", 0x42},
    {"Key Move", 0x43},          {"Key Open", 0x44},          {"Key Verify", 0x45},
    {"Key LPrint", 0x46},        {"Key Over", 0x47},          {"Key Cat", 0x48},
    {"Key Delete", 0x49},        {"Key Colon", 0x4A},         {"Key Left Paren", 0x4B},
    {"Key Right Paren", 0x4C},   {"Key Bright", 0x4D},        {"Key Plus", 0x4E},
    {"Key Left Bracket", 0x4F},  {"Key Right Bracket", 0x50}, {"Key Apostrophe", 0x51},
    {"Key Paper", 0x52},         {"Key Beep", 0x53},          {"Key Quote", 0x54},
    {"Key Break", 0x55},         {"Key Caps Lock", 0x56},     {"Key Pound", 0x57},
    {"Key At", 0x58},            {"Key Ampersand", 0x59},
    {"Key Left Cursor", 0x5A},   {"Key Up Cursor", 0x5B},     {"Key Right Cursor", 0x5C},
    {"Key Down Cursor", 0x5D},   {"Key Register", 0x5E},      {"Key Minus", 0x5F},
    {"Key Asterisk", 0x60},      {"Key Slash", 0x61},         {"Key Caret", 0x62},
    {"Key Period", 0x63},        {"Key Comma", 0x64},         {"Key Equals", 0x65},
    {"Key Greater", 0x66},       {"Key Less", 0x67},          {"Key Greater Equal", 0x68},
    {"Key Less Equal", 0x69},    {"Key Not Equal", 0x6A},     {"Key Dollar", 0x6B},
    {"Key Rus Lat", 0x6C},       {"Key Shadow", 0x6D},
};

} // namespace

void Hobbit::init_rom(std::span<const std::uint8_t> image) {
  has_shadow_ = image.size() > rom[0].size();
  for (std::size_t bank = 0; bank < rom.size(); ++bank) {
    auto& target = bank < 3 ? rom[bank] : shadow_rom_;
    const auto start = bank * target.size();
    if (start < image.size()) {
      std::copy_n(image.begin() + static_cast<std::ptrdiff_t>(start), std::min(target.size(), image.size() - start),
                  target.begin());
    }
  }
  rom[3] = shadow_rom_;  // (for whoever looks at the ROMs)
  reset_logic();
}

// While bit 7 of the port is set the hardware's own switches override the configuration in it.
int Hobbit::configuration() const {
  if ((system_ & kHardwareSwitching) != 0) {
    if (shadow_) {
      return kShadowA;
    }
    if (dos_) {
      return kDos;
    }
  }
  return system_ & kConfigurationBits;
}

std::uint8_t Hobbit::read_low(std::uint16_t addr) const {
  constexpr std::uint16_t kHalf = 0x2000;
  switch (configuration()) {
  case kBasic:
  case kBasicToo: return rom[0][addr];
  case kDos: return rom[1][addr];
  case kForth: return rom[2][addr];
  case kShadowB:
    if (addr < kHalf) {
      return shadow_rom_[addr];
    }
    break;
  case kShadowA:
    if (addr < kHalf) {
      return shadow_rom_[static_cast<std::size_t>(kHalf + addr)];
    }
    break;
  default: break;
  }
  return ram[kLowBank][addr];
}

std::uint8_t Hobbit::read_bus(std::uint16_t addr) {
  if (addr >= 0x4000) {
    return Clone48::read_bus(addr);
  }
  return read_low(addr);
}

void Hobbit::write_bus(std::uint16_t addr, std::uint8_t value) {
  if (addr >= 0x4000) {
    Clone48::write_bus(addr, value);
    return;
  }
  const int chosen = configuration();
  const bool all_ram = chosen == kAllRam || chosen == kAllRamToo;
  const bool upper_ram = (chosen == kShadowA || chosen == kShadowB) && addr >= 0x2000;
  if (all_ram || upper_ram) {
    ram[kLowBank][addr] = value;
  }
}

// The second byte of the shadow system's RETN is the last it fetches: the return address comes from the other memory.
// (Told by the stack's address, as the tracer and the debugger read the opcode's bytes too. A stack above the ROMs is
// the same in both, and is not read through here.)
std::uint8_t Hobbit::read_memory(std::uint16_t addr) {
  if (leaving_ && addr == ((cpu_.Regs[Cpu::SPh] << 8) | cpu_.Regs[Cpu::SPl])) {
    leave_shadow();
  }
  return read_bus(addr);
}

void Hobbit::leave_shadow() {
  leaving_ = false;
  shadow_ = false;
  rebuild_memory_map();
}

// Reads go straight to the memory but in the shadow configurations, whose lowest 16K is half ROM and half RAM.
void Hobbit::rebuild_memory_map() {
  Clone48::rebuild_memory_map();
  std::uint8_t* low = nullptr;
  switch (configuration()) {
  case kBasic:
  case kBasicToo: low = rom[0].data(); break;
  case kDos: low = rom[1].data(); break;
  case kForth: low = rom[2].data(); break;
  case kAllRam:
  case kAllRamToo: low = ram[kLowBank].data(); break;
  default: break;
  }
  read_map_[0] = low;
  write_map_[0] = low == ram[kLowBank].data() ? ram[kLowBank].data() : nullptr;
  write_map_valid_ = low != nullptr;
}

std::uint8_t Hobbit::fetch_screen_memory(std::uint16_t addr) {
  constexpr std::size_t kUpperScreen = 0x2000;  // &E000, in the bank at &C000
  if (has_shadow_ && (network_.command() & devices::I8251::kDataTerminalReady) == 0) {
    return ram[2][kUpperScreen + (addr & 0x1FFF)];
  }
  return ram[0][addr & 0x3FFF];
}

void Hobbit::reset_logic() {
  system_ = has_shadow_ ? kHardwareSwitching : std::uint8_t{0};
  shadow_ = has_shadow_;
  dos_ = false;
  nmi_pending_ = false;
  leaving_ = false;
  key_ = 0;
  counter_ = 0;
  row_ = 0xFF;
  network_.reset();
  next_scan_ = cpu_.TotalExecutedCycles;
  rebuild_memory_map();
}

void Hobbit::hard_reset() {
  Clone48::hard_reset();
  reset_logic();
}

void Hobbit::soft_reset() {
  SpectrumBase::soft_reset();
  reset_logic();
}

// A snapshot of a 48K wants BASIC's ROM and the screen at &4000, and the shadow system to keep out of its way.
void Hobbit::prepare_for_snapshot() {
  shadow_ = false;
  system_ = kHardwareSwitching | kKeyScanOff | kMaskPortNmi | kMaskKeyNmi;
  constexpr std::uint8_t kAsynchronous = 0x4D;
  network_.reset();
  network_.write_control(kAsynchronous);
  network_.write_control(devices::I8251::kDataTerminalReady);
  rebuild_memory_map();
}

void Hobbit::raise_nmi() {
  if (nmi_pending_ || shadow_) {
    return;
  }
  nmi_pending_ = true;
  cpu_.SetNonMaskableInterrupt(true);
  cpu_.SetNonMaskableInterrupt(false);
}

// Every instruction's first opcode fetch, before it is read.
void Hobbit::trap_trdos(std::uint16_t addr) {
  if (cpu_.TotalExecutedCycles >= next_scan_) {
    next_scan_ = cpu_.TotalExecutedCycles + ula_->clock_speed / kScansPerSecond;
    scan_keys();
  }
  if (leaving_) {
    leave_shadow();
  }
  if (addr >= 0x4000) {
    if (shadow_ || dos_) {
      shadow_ = false;
      dos_ = false;
      rebuild_memory_map();
    }
    return;
  }
  if (addr == kNmiEntry && nmi_pending_) {
    nmi_pending_ = false;
    shadow_ = true;
    rebuild_memory_map();
    return;
  }
  if (shadow_ && addr == kShadowReturn) {
    leaving_ = true;
    return;
  }
  if (configuration() > kBasicToo) {
    return;
  }
  if ((addr & 0xFF00) == 0x3D00 && (system_ & kHardwareSwitching) != 0) {
    dos_ = true;
    rebuild_memory_map();
  } else if (has_shadow_ && std::ranges::find(kTraps, addr) != kTraps.end()) {
    raise_nmi();
  }
}

void Hobbit::press_extended_key(const std::string& name) {
  for (const auto& key : kExtraKeys) {
    if (name == key.control) {
      frame_key_ = key.code;
      return;
    }
  }
  SpectrumBase::press_extended_key(name);
}

// The code of a key that is down, or 0: the extra keys' own, or a Spectrum key's half row and bit.
int Hobbit::key_code() const {
  if (frame_key_ != 0) {
    return kKeyDown | frame_key_;
  }
  for (int line = 0; line < 8; ++line) {
    for (int bit = 0; bit < 5; ++bit) {
      if (keyboard_.key(line * 5 + bit)) {
        return kKeyDown | (((7 - line) >> 1) << 4) | ((line & 1) != 0 ? 5 - bit : 13 - bit);
      }
    }
  }
  return 0;
}

void Hobbit::scan_keys() {
  const int code = key_code();
  if (code == key_ || (code == 0 && (key_ & kKeyDown) == 0)) {
    return;
  }
  if (code == 0) {
    key_ = static_cast<std::uint8_t>(key_ & ~kKeyDown);
    return;
  }
  key_ = static_cast<std::uint8_t>(code);
  if (!has_shadow_ || (system_ & kKeyScanOff) != 0) {
    return;
  }
  const bool extra = (code & ~kKeyDown) >= kFirstExtraKey;
  const bool extra_keys_only = (system_ & kExtraKeysNmi) != 0;
  if (extra_keys_only ? extra : (system_ & kMaskKeyNmi) == 0) {
    raise_nmi();
  }
}

std::uint8_t Hobbit::read_port(std::uint16_t port) {
  if (std::uint8_t mouse = 0; kempston_mouse_read(port, mouse)) [[unlikely]] {
    return mouse;
  }
  if (std::uint8_t sound = 0; ay_interface_read(port, sound)) [[unlikely]] {
    return sound;
  }
  const auto low = static_cast<std::uint8_t>(port);
  switch (low) {
  case 0xFE: {
    int result = 0xFF;
    (void)keyboard_.read_port(port, result);
    input_read_ = true;
    (void)tape_->read_port(port, result);
    if (current_frame_cycle() < kRetraceLines * ula_->scanline_time) {
      result &= ~kRetraceBit;
    }
    if (!shadow_) {
      row_ = static_cast<std::uint8_t>(port >> 8);
    }
    if (has_shadow_ && (system_ & kMaskPortNmi) == 0) {
      raise_nmi();
    }
    return static_cast<std::uint8_t>(result);
  }
  // (These two are read off the shadow system: it puts an extra key into the answer to the program's own read of the
  // row its table gives, and sounds its click over the border's colour.)
  case kPortRow: {
    constexpr int kRowShift = 5;
    constexpr int kLastRow = 7;
    return static_cast<std::uint8_t>((std::min(std::countl_one(row_), kLastRow) << kRowShift) | 0x1F);
  }
  case kPortBorder: return last_fe;
  case kPortSystem:
    input_read_ = true;
    if ((key_ & kKeyDown) != 0) {
      return key_;
    }
    counter_ = static_cast<std::uint8_t>((counter_ + 1) & 0x7F);
    return counter_;
  case 0x1F:
  case 0x3F:
  case 0x5F:
  case 0x7F:
  case 0xFF: {
    int result = 0xFF;
    (void)disk_->read_port(port, result);
    return static_cast<std::uint8_t>(result);
  }
  case kPortNetworkData: return network_.read_data();
  case kPortNetworkControl: return network_.status();
  default: return 0xFF;
  }
}

void Hobbit::write_port(std::uint16_t port, std::uint8_t value) {
  (void)ay_interface_write(port, value);
  switch (static_cast<std::uint8_t>(port)) {
  case 0xFE:
    last_fe = value;
    last_ula_out_byte = value;
    ula_out(port, value);
    break;
  case kPortSystem:
    system_ = value;
    rebuild_memory_map();
    break;
  case 0x1F:
  case 0x3F:
  case 0x5F:
  case 0x7F:
  case 0xFF: (void)disk_->write_port(port, value); break;
  case kPortNetworkData: network_.write_data(value); break;
  case kPortNetworkControl: network_.write_control(value); break;
  default: break;
  }
}

void Hobbit::sync_model_state(emu::StateArchive& ar) {
  ar.section("hobbit", 1, [&] {
    network_.sync_state(ar);
    ar.sync("system", system_);
    ar.sync("shadow", shadow_);
    ar.sync("dos", dos_);
    ar.sync("nmi_pending", nmi_pending_);
    ar.sync("leaving", leaving_);
    ar.sync("key", key_);
    ar.sync("counter", counter_);
    ar.sync("row", row_);
    ar.sync("frame_key", frame_key_);
    ar.sync("next_scan", next_scan_);
  });
}

} // namespace vitrine::cores::zx
