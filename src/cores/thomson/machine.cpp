// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Antoine Mine
// Derived from: MAME src/mame/thomson/thomson_m.cpp and to_video.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/thomson/machine.h"

#include <algorithm>

namespace vitrine::cores::thomson {
namespace {
constexpr int kClock = 1000000, kLineCycles = 64, kLines = 312, kDots = 512;
constexpr int kDisplay = 47 * kLineCycles + 7, kActive = 200 * kLineCycles - 24;
constexpr int kPlane = 0x2000, kBank = 0x4000, kExpansion = 0x8000;
constexpr int kPagedRam = 0xa000, kToController = 0xe000, kMoCart = 0xb000;
constexpr int kToIo = 0xe7c0, kMoIo = 0xa7c0;
constexpr int kSystemPia = 8, kGamePia = 12, kGate = 0x24, kMoBank = 11;
constexpr int kBankEnable = 4, kBankWrite = 8, kMoExtra = 0xc000;
constexpr int kPiaOrder[] = {0, 2, 1, 3}; // RS0 and RS1 exchanged on both PIAs
enum GateRegister { kCountHigh, kCountLow, kHorizontal, kVertical };
constexpr int kLt3 = 0x80, kInil = 0x40, kInit = 0x80, kPenEnable = 1;

// thom_pal_init with MAME's 1/2.8 correction already applied. The MO5 PROM is linear
// (Manuel technique du MO5, p.19). Store opaque ARGB, including palette entry zero.
constexpr std::uint32_t kToPalette[] = {0xff000000, 0xffff0000, 0xff00ff00, 0xffffff00, 0xff0000ff, 0xffff00ff,
                                        0xff00ffff, 0xffffffff, 0xffc2c2c2, 0xffdc8f8f, 0xff8fdc8f, 0xffdcdc8f,
                                        0xff8f8fdc, 0xffdc8fdc, 0xffc2f8f8, 0xffe4c200};
constexpr std::uint32_t kMoPalette[] = {0xff000000, 0xffff5555, 0xff00ff00, 0xffffff00, 0xff5555ff, 0xffff00ff,
                                        0xff55ffff, 0xffffffff, 0xffaaaaaa, 0xffffaaaa, 0xffaaffaa, 0xffffffaa,
                                        0xff55aaff, 0xffffaaff, 0xffaaffff, 0xffffaa55};

devices::CrtMonitor::Profile profile() {
  devices::CrtMonitor::Profile tube;
  tube.line_pixels = kDots;
  tube.buffer_width = kDots;
  tube.pixel_hz = 8 * kClock;
  tube.field_lines = kLines;
  tube.buffer_lines = 2 * kLines;
  tube.trim_left = 24;
  tube.trim_right = 104;
  tube.trim_top = 48; // Three lines of vertical sync, then 24 lines before the visible border.
  tube.trim_bottom = 96;
  return tube;
}
} // namespace

Machine::Machine(Model model, bool extension) : monitor_(profile()), model_(model), extension_(extension) {
  synth_.set_rates(kClock, emu::kAudioSampleRate);
  rom_.fill(0xff);
  keys_.fill(0xff);
  reset(true);
}

std::span<std::uint8_t> Machine::installed_ram() {
  // Includes both video planes. MAME configures the MO with four extra
  // 16 KiB pages and the expanded TO7/70 with six paged banks in total.
  const std::size_t kib = mo() ? 112 : model_ == Model::To770 ? (extension_ ? 128 : 64) : (extension_ ? 40 : 24);
  return std::span(ram_).first(kib * 1024);
}

void Machine::reset(bool power) {
  if (power) {
    ram_.fill(0);
    if (model_ == Model::To7) {
      std::fill_n(ram_.begin() + kPlane, kPlane, static_cast<std::uint8_t>(0xc0));
    }
    cpu_.power_on();
  }
  cpu_.reset();
  timer_ = {};
  disk_.reset();
  system_.reset();
  game_.reset();
  mo_bank_ = 0;
  ram_bank_ = 0;
  cart_bank_ = 0;
  pen_enabled_ = false;
  pen_count_ = 0;
  interrupt_pending_ = false;
}

void Machine::cartridge(std::span<const std::uint8_t> bytes) {
  cart_.fill(0x39); // RTS in the empty socket (MAME ROM_FILL)
  std::copy(bytes.begin(), bytes.end(), cart_.begin());
  banks_ = static_cast<int>((bytes.size() + kBank - 1) / kBank);
  cart_bank_ = 0;
}

int Machine::ram_offset(int address) const {
  const int base = mo() ? 0 : kBank;
  if (address < base) {
    return -1;
  }
  if (address < base + kPlane) {
    const int port = mo() ? system_.a.output : timer_.output();
    return address - base + ((port & 1) != 0 ? 0 : kPlane); // POINT selects forme
  }
  if (mo()) {
    // Blitz! (TOSEC FD) copies 16 KiB at $5F00 with $A7CB=$0C, then
    // protects the copy with $04 before jumping through the reset vector.
    if (address >= kMoCart && address < kMoCart + kBank && banks_ != 4 && (mo_bank_ & kBankEnable) != 0) {
      return kMoExtra + (mo_bank_ & 3) * kBank + address - kMoCart;
    }
    return address < kPagedRam ? address + kPlane : -1;
  }
  if (model_ == Model::To7) {
    return address < kExpansion + (extension_ ? kBank : 0) ? address - kPlane : -1;
  }
  if (address >= kToController || (address >= kPagedRam && !extension_ && ram_bank_ >= 2)) {
    return -1;
  }
  return address - kPlane + (address >= kPagedRam ? ram_bank_ * kBank : 0);
}

void Machine::update_bank() {
  // TO7/70's bank decoder leaves the selected page alone with all lines high
  // (MAME to770_update_ram_bank). The three low bits still select the keyboard.
  constexpr int kSelect[] = {0xf0, 0xe8, 0x18, 0x98, 0x58, 0xd8};
  // The bank lines are the high-impedance pins, set via the DDR, not
  // the data latch (port_b_z_mask in MAME to770_update_ram_bank).
  const int floating = ~system_.b.direction & 0xf8;
  for (int bank = 0; bank < 6; ++bank) {
    if (floating == kSelect[bank]) {
      ram_bank_ = bank;
    }
  }
}

std::uint8_t Machine::gate_read(int reg) const {
  // to_video.cpp get_vsignal counts in groups of eight pixels, with 24 groups of retrace.
  const int group = static_cast<int>((now_ - frame_start_ + kLines * kLineCycles - kDisplay) % (kLines * kLineCycles));
  const int count = pen_enabled_ ? pen_count_ : (group / kLineCycles) * 320 + (group % kLineCycles) * 8;
  switch (reg) {
  case kCountHigh:
    return static_cast<std::uint8_t>(count >> 8);
  case kCountLow:
    return static_cast<std::uint8_t>(count);
  case kHorizontal:
    // LT3 is group counter bit 3. It starts again at the left edge on every line.
    return static_cast<std::uint8_t>((((pen_enabled_ ? (pen_count_ / 8) % 40 : group) & 8) != 0 ? kLt3 : 0) |
                                     (pen_enabled_ || group % kLineCycles <= 40 ? kInil : 0));
  case kVertical:
    return pen_enabled_ || group < kActive ? kInit : 0;
  default:
    return 0;
  }
}

std::uint8_t Machine::bus_read(int address, bool side_effects) {
  const int offset = ram_offset(address);
  if (offset >= 0) {
    return ram_[offset];
  }
  const int cart = address - (mo() ? kMoCart : 0);
  if (cart >= 0 && cart < kBank && banks_ != 0) {
    const int select = mo() ? 0xffc : 0;
    const bool switching = cart >= select && cart < select + 4;
    // MO's BFFC strobes return the end of the OLD bank (mo5_cartridge_r).
    const auto value = cart_[cart_bank_ * kBank + cart + (mo() && switching && banks_ > 1 ? 0x3000 : 0)];
    if (side_effects && switching && (mo_bank_ & kBankEnable) == 0) {
      cart_bank_ = (cart & 3) % banks_;
    }
    return value;
  }
  const int reg = address - (mo() ? kMoIo : kToIo);
  if (reg < 0 || reg >= 64) {
    return rom_[address];
  }
  if (disk_.enabled_ && ((reg >= DiskController::kRegisters && reg < DiskController::kRegisters + 4) ||
                         reg == DiskController::kControl)) {
    return disk_.read(reg, side_effects);
  }
  if (model_ != Model::To7 && reg >= kGate && reg < kGate + 4) {
    return gate_read(reg - kGate);
  }
  if (!mo() && reg < kSystemPia) {
    if (side_effects && reg == devices::Mc6846::kPort) {
      input_read_ = true; // pen button on port bit 1
    }
    auto copy = timer_;
    return (side_effects ? timer_ : copy).read(reg, static_cast<std::uint8_t>(tape_pin() | (pen_button_ ? 2 : 0)));
  }
  const int system = mo() ? 0 : kSystemPia;
  const bool game = reg >= kGamePia && reg < kGamePia + 4;
  if (!game && (reg < system || reg >= system + 4)) {
    return 0xff;
  }
  auto& pia = game ? game_ : system_;
  const int index = kPiaOrder[reg & 3];
  if (!side_effects) {
    return pia.peek(index);
  }
  const auto& side = (reg & 1) == 0 ? pia.a : pia.b;
  if ((reg & 2) == 0 && (side.control & 4) != 0 && side.direction != 0xff) {
    input_read_ = true; // data register selected, at least one input pin
  }
  const int line = system_.b.output;
  if (game) {
    pia.a.in_sink = directions_;
    pia.b.in_source = buttons_;
  } else if (mo()) {
    pia.a.in_sink = static_cast<std::uint8_t>(0x5f | tape_pin() | (pen_button_ ? 0x20 : 0));
    const int row = 7 - ((line >> 4) & 7);
    const int column = (line >> 1) & 7;
    pia.b.in_source = (keys_[row] & (1 << column)) != 0 ? 0x80 : 0;
  } else if (model_ == Model::To770) {
    pia.a.in_sink = keys_[7 - (line & 7)];
  } else if (!pia.cb2()) {
    const int latch = 0xc000 | (pen_count_ >> 3);
    pia.a.in_sink = static_cast<std::uint8_t>(latch >> 8);
    pia.b.in_source = static_cast<std::uint8_t>(latch);
  } else {
    pia.a.in_sink = 0xff;
    for (int row = 0; row < 8; ++row) {
      if ((line & (1 << row)) == 0) {
        pia.a.in_sink &= keys_[row];
      }
    }
  }
  return pia.read(index, now_ * 16);
}

void Machine::poke_ram(std::uint16_t address, std::uint8_t value) {
  const int offset = ram_offset(address);
  if (offset >= 0) {
    if (model_ == Model::To7 && offset >= kPlane && offset < kBank) {
      value |= 0xc0; // Only six colour RAM chips fitted (to7_vram_w).
    }
    if (!mo() || offset < kMoExtra || (mo_bank_ & kBankWrite) != 0) {
      ram_[offset] = value;
    }
  }
}

std::uint8_t Machine::peek(std::uint16_t address) { return bus_read(address, false); }

std::uint8_t Machine::read(std::uint16_t address) {
  if (mem_access_hook_ && cpu_.data_cycle()) {
    mem_access_hook_(address, false);
  }
  tick();
  return bus_read(address, true);
}

void Machine::write(std::uint16_t address, std::uint8_t value) {
  if (mem_access_hook_) {
    mem_access_hook_(address, true);
  }
  tick();
  const int reg = address - (mo() ? kMoIo : kToIo);
  const int cart = address - (mo() ? kMoCart : 0);
  if (cart >= 0 && cart < kPlane && banks_ != 0 && (mo_bank_ & kBankEnable) == 0) {
    cart_bank_ = (cart & 3) % banks_;
    return;
  }
  if (reg < 0 || reg >= 64) {
    poke_ram(address, value);
    return;
  }
  if (disk_.enabled_ && ((reg >= DiskController::kRegisters && reg < DiskController::kRegisters + 4) ||
                         reg == DiskController::kControl)) {
    disk_.write(reg, value);
  }
  if (io_write_hook_) {
    io_write_hook_(address, value);
  }
  const int system = mo() ? 0 : kSystemPia;
  if (!mo() && reg < kSystemPia) {
    timer_.write(reg, value);
  } else if (reg >= system && reg < system + 4) {
    system_.write(kPiaOrder[reg & 3], value, now_ * 16);
    if (model_ == Model::To770) {
      update_bank();
    }
  } else if (reg >= kGamePia && reg < kGamePia + 4) {
    game_.write(kPiaOrder[reg & 3], value, now_ * 16);
  } else if (reg == kGate && model_ != Model::To7) {
    pen_enabled_ = (value & kPenEnable) != 0;
  } else if (mo() && reg == kMoBank) {
    mo_bank_ = value;
    if (banks_ == 4 && (value & kBankEnable) != 0) {
      cart_bank_ = value & 3;
    }
  }
  sound();
}

void Machine::sound() {
  const bool buzzer = mo() ? (system_.b.out_source & 1) != 0 : timer_.cp2();
  const int level = (buzzer ? 8000 : 0) + (game_.b.out_source & 0x3f) * 160;
  if (level != level_) {
    synth_.add_delta(static_cast<std::uint32_t>(now_ - frame_start_), level - level_, level - level_);
    level_ = level;
  }
}

void Machine::video(int cycle) {
  const int line = cycle / kLineCycles;
  const int group = cycle % kLineCycles;
  const int row = line - 47;
  const int column = group - 7;
  if (!mo() && (cycle == kDisplay || cycle == kDisplay + kActive)) {
    system_.set_cx1(system_.a, cycle != kDisplay, now_ * 16);
  }
  if (mo() && cycle == 0) {
    system_.set_cx1(system_.b, true, now_ * 16);
    system_.set_cx1(system_.b, false, now_ * 16);
  }
  // The pen produces three consecutive line strobes. TO7 firmware subtracts
  // the optical delay stored at $60D2 (MAME TO7_LIGHTPEN_DECAL).
  const bool enabled = model_ == Model::To7 ? !system_.cb2() : pen_enabled_;
  if (enabled && row >= pen_y_ - 1 && row <= pen_y_ + 1 && column == pen_x_ / 8 && pen_x_ >= 0 && pen_x_ < 320 &&
      pen_y_ >= 0 && pen_y_ < 200) {
    pen_count_ = row * 320 + pen_x_ + (mo() ? 12 : 17);
    auto& side = mo() ? system_.a : system_.b;
    system_.set_cx1(side, true, now_ * 16);
    system_.set_cx1(side, false, now_ * 16);
  }
  const auto* palette = mo() ? kMoPalette : kToPalette;
  const int port = mo() ? system_.a.output : timer_.output();
  const int intensity = model_ == Model::To770 && (port & 4) == 0 ? 8 : 0;
  int paper = mo() ? (port >> 1) & 15 : ((port >> 4) & 7) | intensity;
  int ink = paper;
  int bits = 0;
  if (row >= 0 && row < 200 && column >= 0 && column < 40) {
    const int index = row * 40 + column;
    bits = ram_[index];
    const int colour = ram_[kPlane + index];
    // MAME UPDATE_LOW(to770): inverse pastel bits 7 and 6, BGR triples below.
    paper = mo() ? colour & 15 : ((colour & 7) | ((colour >> 4) & 8)) ^ 8;
    ink = mo() ? colour >> 4 : ((colour >> 3) & 15) ^ 8;
  }
  for (int pixel = 0; pixel < 8; ++pixel) {
    const int dot = group * 8 + pixel;
    monitor_.video_clock(palette[(bits & (0x80 >> pixel)) != 0 ? ink : paper], dot >= kDots - 46 && dot < kDots - 6,
                         line < 3, render_);
  }
}

// TapeBlock periods are in 3.5 MHz units. Count half units to retain the fraction
// across edges, with CA2 high freezing even a partially played pulse. Using a local
// cursor avoids calling the deck notification and string formatting paths on the bus.
void Machine::seek(std::size_t block) {
  block_ = block;
  pulse_ = 0;
  remaining_ = 0;
  tape_time_ = 0;
  tape_level_ = false;
  if (tape_) {
    for (std::size_t i = 0; i < block_ && i < tape_->size(); ++i) {
      for (int period : (*tape_)[i].periods) {
        tape_time_ += 2LL * period;
      }
    }
  }
}

int Machine::tape_pin() const { return tape_ && (system_.ca2() || tape_level_) ? 0x80 : 0; }

void Machine::clock_tape() {
  while (remaining_ <= 0) {
    const auto& block = (*tape_)[block_];
    if (pulse_ >= block.periods.size()) {
      pulse_ = 0;
      if (++block_ == tape_->size()) {
        playing_ = false;
        return;
      }
      continue;
    }
    remaining_ += 2LL * block.periods[pulse_];
    tape_level_ = pulse_ < block.levels.size() ? block.levels[pulse_] != 0 : !tape_level_;
    ++pulse_;
  }
  remaining_ -= 7;
  tape_time_ += 7;
}

void Machine::tick() {
  if (disk_.enabled_) {
    disk_.tick();
  }
  if (motor()) {
    clock_tape();
  }
  const int cycle = static_cast<int>((now_ - frame_start_) % kFrameCycles);
  if (cycle < kLines * kLineCycles) {
    video(cycle);
  }
  if (!mo()) {
    timer_.tick();
  }
  ++now_;
  system_.run_events(now_ * 16);
  game_.run_events(now_ * 16);
  cpu_.irq = timer_.irq() || game_.irqa() || game_.irqb() || (mo() && system_.irqb());
  cpu_.firq = system_.irqa() || (!mo() && system_.irqb());
}

void Machine::instruction_start(std::uint16_t pc) {
  if (step_hook_) {
    step_hook_(pc, interrupt_pending_);
  }
  interrupt_pending_ = false;
}

void Machine::execute_frame(bool render) {
  render_ = render;

  game_.set_cx1(game_.a, (buttons_ & 4) != 0, now_ * 16);
  game_.set_cx1(game_.b, (buttons_ & 8) != 0, now_ * 16);
  game_.a.cx2_in_sink = (buttons_ & 0x40) != 0;
  game_.b.cx2_in_source = (buttons_ & 0x80) != 0;
  game_.update_ca2(now_ * 16);
  game_.update_cb2(now_ * 16);
  while (now_ < frame_start_ + kFrameCycles) {
    cpu_.step();
  }
  frame_start_ += kFrameCycles;
  monitor_.end_frame();
  audio_ = synth_.end_frame(kFrameCycles);
}

void Machine::sync_state(emu::StateArchive& archive) {
  archive.sync_array("ram", installed_ram());
  auto block = static_cast<std::uint64_t>(block_);
  auto pulse = static_cast<std::uint64_t>(pulse_);
  archive.sync("block", block);
  archive.sync("pulse", pulse);
  block_ = static_cast<std::size_t>(block);
  pulse_ = static_cast<std::size_t>(pulse);
  archive.sync("playing", playing_);
  archive.sync("remaining", remaining_);
  archive.sync("tape_time", tape_time_);
  archive.sync("tape_level", tape_level_);
  archive.sync("now", now_);
  archive.sync("frame_start", frame_start_);
  archive.sync("level", level_);
  archive.sync("cart_bank", cart_bank_);
  archive.sync("mo_bank", mo_bank_);
  archive.sync("ram_bank", ram_bank_);
  archive.sync("pen_enabled", pen_enabled_);
  archive.sync("pen_count", pen_count_);
  archive.sync("interrupt_pending", interrupt_pending_);
  if (disk_.enabled_) {
    archive.section("cd90", 1, [&] { disk_.sync_state(archive); });
  }
  cpu_.sync_state(archive);
  archive.section("system", 1, [&] { system_.sync_state(archive); });
  archive.section("game", 1, [&] { game_.sync_state(archive); });
  archive.section("timer", 1, [&] { timer_.sync_state(archive); });
  synth_.sync_state(archive);
  monitor_.sync_state(archive);
}

} // namespace vitrine::cores::thomson
