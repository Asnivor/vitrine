// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2gs.cpp, apple2gs_cpu.cpp, apple2gs_cpu.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/apple2gs/machine.h"

#include <algorithm>
#include <bit>

#include "common/least.h"

namespace vitrine::cores::apple2gs {

namespace {

constexpr std::uint32_t kBoardRam01 = 0x20000, kBoardRam03 = 0x100000;

// A counter that never stops asks for a refresh of the fast RAM this often. Its phase against the scan line is odd on
// the machines measured; which odd clock depends on when the machine was switched on.
constexpr std::uint64_t kRefreshClocks = 50, kRefreshPhase = 49;

// The Mega II begins vertical blanking a cycle before the picture's right edge, and the VGC reads the next line's
// control byte eight cycles after.
constexpr int kBlankingCycle = kFirstColumn + kColumns - 1;
constexpr int kControlCycle = kBlankingCycle + 8;
constexpr int kPictureLines = 192, kSuperLines = 200;
// The line at which the vertical counter wraps from 511 to its preset, when the 50 Hz bit takes effect.
constexpr int kWrapLine = 256 + kTopBorder;

// The counters are two cycles ahead of the picture, and the floating bus one.
constexpr int kCounterLead = 2, kFloatingLead = 1;
// A byte written to the display is first shown in the column two cycles on.
constexpr int kDisplayLead = 2;

constexpr std::uint32_t kAux = 0x10000;

constexpr int kSpeakerLevel = 500; // for each of its sixteen volumes
constexpr int kSoundShift = 11;    // one oscillator at full volume reaches an eighth of the output

constexpr bool in_range(unsigned value, unsigned first, unsigned end) { return value >= first && value < end; }

} // namespace

Machine::Machine(Model model, std::size_t expansion_ram, Roms roms)
    : model_(model), rom3_(model == Model::Rom03), roms_(std::move(roms)),
      board_ram_(rom3_ ? kBoardRam03 : kBoardRam01), slow_(0x20000), cpu_(*this), video_(slow_, roms_.characters),
      keys_(rom3_, roms_.keyboard),
      serial_(devices::Z8530::Clocks{kMasterNumerator, kMasterDenominator, 3'579'545, 3'686'400}) {
  const std::size_t most = 0x800000 - board_ram_; // banks $00-$7F
  const std::size_t card = std::min(expansion_ram, most);
  fast_.resize(board_ram_ + card);
  if (card != 0) {
    card_mask_ = static_cast<std::uint32_t>(std::bit_ceil(card) - 1);
  }
  synth_.set_rates(kMasterHz, emu::kAudioSampleRate);
  // The synth's output is allocated before the machine runs.
  synth_.end_frame(static_cast<std::uint32_t>(kLinesPal + 1) * kLineClocks);
  synth_.clear();
  power_on();
}

void Machine::power_on() {
  std::ranges::fill(fast_, std::uint8_t{0});
  std::ranges::fill(slow_, std::uint8_t{0});
  now_ = access_ = refreshes_ = 0;
  line_ = 0;
  lines_ = kLinesNtsc;
  frames_ = 0;
  seconds_ = 0;
  frame_start_ = 0;
  frame_done_ = false;
  line_at_ = kLineClocks;
  blanking_at_ = cycle_start(kBlankingCycle);
  control_at_ = cycle_start(kControlCycle);
  second_at_ = kMasterNumerator / kMasterDenominator;
  sound_at_ = 0;
  video_.power_on();
  sound_.power_on();
  serial_.reset(access_);
  serial_.set_cts(devices::Z8530::kChannelA, true, access_);
  serial_.set_dcd(devices::Z8530::kChannelA, true, access_);
  clock_.set_enabled(false);
  soft_reset();
  video_.switches.new_video = 0x01;
  rom_bank_ = false;
  shadow_ = 0;
  speed_ = kSpeedFast;
  slots_ = 0;
  motors_ = 0;
  dma_bank_ = 0;
  slow_mode_ = false;
  blank_flags_ = blank_enables_ = 0;
  vgc_ = 0;
  clock_data_ = clock_control_ = 0;
  monochrome_ = 0;
  program_byte_ = 0;
  blanking_ = false;
  annunciator3_ = false;
  speaker_ = false;
  speaker_level_ = left_ = right_ = 0;
  paddle_ends_.fill(0);
  disks_.reset(0);
  cpu_.power_on();
  keys_.power_on(0);
  in_reset_ = true;
  schedule();
}

// What the reset line does to the Mega II and the VGC.
void Machine::soft_reset() {
  auto& v = video_.switches;
  v.new_video = 0x41;
  v.store80 = false;
  v.page2 = false;
  v.hires = false;
  v.columns80 = false;
  v.alternate_set = false;
  v.text = true;
  v.mixed = false;
  alt_zero_page_ = read_aux_ = write_aux_ = false;
  internal_slots_ = slot3_rom_ = internal_c800_ = false;
  card_read_ = card_prewrite_ = false;
  card_bank2_ = card_write_ = true;
  irq_sources_ = 0;
  cpu_.set_irq(false);
}

// ---- time ----

void Machine::schedule() {
  next_event_ = least(line_at_, blanking_at_, control_at_, second_at_, sound_at_, serial_.next_event());
}

void Machine::run_events(std::uint64_t time) {
  while (next_event_ <= time) {
    const std::uint64_t at = next_event_;
    if (at >= second_at_) {
      second_event();
    } else if (at >= blanking_at_) {
      blanking_event();
      blanking_at_ += kLineClocks;
    } else if (at >= control_at_) {
      control_event();
      control_at_ += kLineClocks;
    } else if (at >= sound_at_) {
      run_sound(at);
    } else if (at >= serial_.next_event()) {
      serial_.advance(at);
      set_irq(kIrqSerial, serial_.irq());
    } else {
      start_line();
      line_at_ += kLineClocks;
    }
    schedule();
  }
}

void Machine::start_line() {
  run_keys(line_at_);
  disks_.run_to(line_at_);
  ++line_;
  if (line_ >= lines_) {
    video_.end_frame(line_);
    frame_lines_ = static_cast<std::uint32_t>(line_);
    line_ = 0;
    ++frames_;
    frame_done_ = true;
  } else {
    video_.run_to(line_, 0);
  }
}

// One cycle before the end of the picture's columns, for the line to come.
void Machine::blanking_event() {
  const int next = line_ + 1;
  if (next == kTopBorder) {
    blanking_ = false;
  } else if (next == kTopBorder + kPictureLines) {
    blanking_ = true;
    blank_flags_ |= kBlankFlag; // set even with the interrupt off
    if ((blank_enables_ & kBlankFlag) != 0) {
      raise(kIrqBlank);
    }
    run_keys(blanking_at_);
    keys_.set_vertical_blank(true);
  } else if (next == kTopBorder + kPictureLines + 1) {
    run_keys(blanking_at_);
    keys_.set_vertical_blank(false);
  }
  if (next == kWrapLine % lines_) {
    lines_ = (video_.switches.language & 0x10) != 0 ? kLinesPal : kLinesNtsc;
    // The "quarter second" interrupt comes every sixteen frames.
    if ((frames_ & 15) == 0) {
      blank_flags_ |= kQuarterFlag;
      if ((blank_enables_ & kQuarterFlag) != 0) {
        raise(kIrqQuarter);
      }
    }
  }
}

void Machine::control_event() {
  video_.run_to(line_, kControlCycle);
  const int next = (line_ + 1 >= lines_ ? 0 : line_ + 1) - kTopBorder;
  if (!video_.switches.super() || next < 0 || next >= kSuperLines) {
    return;
  }
  if ((video_.latch_control(next) & 0x40) != 0) {
    vgc_ |= kScanFlag; // set even with the interrupt off
    if ((vgc_ & kScanEnable) != 0) {
      raise(kIrqScan);
    }
  }
}

void Machine::second_event() {
  ++seconds_;
  second_at_ = (seconds_ + 1) * kMasterNumerator / kMasterDenominator;
  clock_.tick();
  vgc_ |= kSecondFlag;
  if ((vgc_ & kSecondEnable) != 0) {
    raise(kIrqSecond);
  }
}

void Machine::sound_level(std::uint64_t time, int left, int right) {
  const auto at = static_cast<std::uint32_t>(time > frame_start_ ? time - frame_start_ : 0);
  synth_.add_delta(at, left - left_, right - right_);
  left_ = left;
  right_ = right;
}

auto Machine::sound_sink() {
  return [this](std::uint64_t time, std::span<const std::int32_t> channels) {
    // Channel 0 is the right side of a stereo card; the machine's own amplifier takes both.
    const int right = channels[0] >> kSoundShift;
    const int left = channels[1] >> kSoundShift;
    if (stereo_) {
      sound_level(time, left + speaker_level_, right + speaker_level_);
    } else {
      sound_level(time, left + right + speaker_level_, left + right + speaker_level_);
    }
  };
}

// The DOC runs a line at a time, or an oscillator at a time while one of them may interrupt.
void Machine::run_sound(std::uint64_t time) {
  sound_.run_to(time, sound_sink());
  set_irq(kIrqSound, sound_.irq());
  sound_at_ = time + (sound_.may_interrupt() ? 16 : kLineClocks);
}

void Machine::run_keys(std::uint64_t time) {
  keys_.run_to(time);
  set_irq(kIrqKeys, keys_.irq());
  const bool held = keys_.holds_reset();
  if (held && !in_reset_) {
    video_.run_to(line_, cycle_of(time));
    soft_reset();
  }
  if (!held && in_reset_) {
    cpu_.reset();
  }
  in_reset_ = held;
}

std::uint32_t Machine::run_frame(bool drawing) {
  video_.set_drawing(drawing);
  frame_done_ = false;
  while (!frame_done_) {
    if (in_reset_) {
      now_ += 16;
      access_ = now_;
      run_events(now_);
      run_keys(now_);
      continue;
    }
    if (hooks.instruction) {
      hooks.instruction();
    }
    cpu_.execute();
  }
  const std::uint32_t length = frame_lines_ * kLineClocks;
  const std::uint64_t end = frame_start_ + length;
  if (now_ >= end) {
    run_sound(end);
    schedule();
  }
  frame_start_ = end;
  return length;
}

inline void Machine::begin_cycle(Speed speed) {
  // Whatever the refresh counter asked for by now is done as this cycle starts; only the fast RAM has to wait for it.
  const std::uint64_t refreshes = (now_ + kRefreshClocks - kRefreshPhase) / kRefreshClocks;
  const bool refresh = refreshes != refreshes_;
  refreshes_ = refreshes;
  if (slow_mode_ || speed == Speed::Slow) {
    std::uint32_t length = 0;
    const std::uint64_t start = next_cycle(now_, length);
    access_ = start + length - 1;
  } else {
    access_ = now_ + (refresh && speed == Speed::Ram ? 9 : 4);
  }
  if (access_ >= next_event_) {
    run_events(access_);
  }
  now_ = access_ + 1;
}

std::uint8_t Machine::read(std::uint32_t address, devices::W65816Read kind) {
  const bool vector = kind == devices::W65816Read::Vector;
  begin_cycle(speed_of(address, false, vector));
  if (vector) {
    // The FPI takes interrupt vectors from the ROM, unless the I/O and language-card space is switched out.
    return (shadow_ & kNoIo) != 0 ? fast_[address & 0xFFFF] : roms_.system[0x30000 + (address & 0xFFFF)];
  }
  const std::uint8_t value = read_bus<true>(address);
  if (kind == devices::W65816Read::Data) {
    if (hooks.ram && (address & 0xF000) != 0xC000 && (address >> 16) < 0xF0) {
      hooks.ram(address, false);
    }
  } else {
    program_byte_ = value;
  }
  return value;
}

void Machine::write(std::uint32_t address, std::uint8_t value) {
  begin_cycle(speed_of(address, true, false));
  if (hooks.any()) {
    const std::uint32_t bank = address >> 16;
    const bool io = (address & 0xF000) == 0xC000 && (bank >= 0xE0 || (bank < 2 && (shadow_ & kNoIo) == 0));
    if (io && hooks.port_write) {
      hooks.port_write(address, value);
    } else if (!io && hooks.ram && bank < 0xF0) {
      hooks.ram(address, true);
    }
  }
  write_bus(address, value);
}

void Machine::internal(std::uint32_t /*address*/) { begin_cycle(Speed::Fast); }

// What the FPI makes of an access: it knows which addresses are its own RAM and ROM, and which are the Mega II's.
Machine::Speed Machine::speed_of(std::uint32_t address, bool write, bool vector) const {
  const std::uint32_t bank = address >> 16;
  const auto a = static_cast<std::uint16_t>(address);
  if (vector) {
    return (shadow_ & kNoIo) != 0 ? Speed::Ram : Speed::Fast;
  }
  if (bank >= 0xF0) {
    return Speed::Fast;
  }
  if ((bank & 0xFE) == 0xE0) {
    return (a & 0xF000) == 0xC000 ? io_speed(a, write) : Speed::Slow;
  }
  bool aux = (bank & 1) != 0;
  if (bank >= 2) {
    if ((speed_ & kShadowAllBanks) == 0) {
      return bank < 0x80 ? Speed::Ram : Speed::Fast;
    }
    if (a >= 0xD000) {
      return Speed::Ram;
    }
  } else if (a < 0xC000) {
    if (!write) {
      return Speed::Ram;
    }
    aux = aux || auxiliary(a, true);
  } else if ((shadow_ & kNoIo) == 0 && a >= 0xD000) {
    return write || card_read_ ? Speed::Ram : Speed::Fast;
  }
  if (a < 0xC000) {
    return write && shadowed(a, aux) ? Speed::Slow : Speed::Ram;
  }
  return (shadow_ & kNoIo) != 0 ? Speed::Ram : io_speed(a, write);
}

Machine::Speed Machine::io_speed(std::uint16_t address, bool write) const {
  if (address < 0xC080) {
    const unsigned port = address & 0x7F;
    if (in_range(port, 0x35, 0x38)) { // the FPI's own registers
      return Speed::Fast;
    }
    if (port == 0x2D || port == 0x68 || port >= 0x71) {
      return write ? Speed::Slow : Speed::Fast;
    }
    return Speed::Slow;
  }
  return address >= 0xC100 && internal_rom(address) ? Speed::Fast : Speed::Slow;
}

// ---- memory ----

bool Machine::auxiliary(std::uint16_t address, bool write) const {
  if (address < 0x200) {
    return alt_zero_page_;
  }
  const auto& v = video_.switches;
  if (v.store80 && (in_range(address, 0x400, 0x800) || (v.hires && in_range(address, 0x2000, 0x4000)))) {
    return v.page2;
  }
  return write ? write_aux_ : read_aux_;
}

// The language card: 16 KB of RAM behind the ROM, whose second bank at $D000 is the RAM the I/O space hides.
std::uint32_t Machine::card_address(std::uint16_t address, bool aux) const {
  const std::uint32_t place = address < 0xE000 && card_bank2_ ? address - 0x1000u : address;
  return place + (aux ? kAux : 0);
}

std::uint8_t Machine::card_rom(std::uint16_t address) const {
  return roms_.system[0x30000u + address - (rom_bank_ && !rom3_ ? 0x4000u : 0u)];
}

// Where a bank's address is in the fast RAM, or past its end where there is none.
std::uint32_t Machine::populated(std::uint32_t address) const {
  if (address < board_ram_ || card_mask_ == 0) {
    return address;
  }
  return board_ram_ + ((address - board_ram_) & card_mask_);
}

bool Machine::shadowed(std::uint16_t address, bool aux) const {
  if (in_range(address, 0x0400, 0x0800)) {
    return (shadow_ & kNoText1) == 0;
  }
  if (in_range(address, 0x0800, 0x0C00)) {
    return rom3_ && (shadow_ & kNoText2) == 0;
  }
  if (in_range(address, 0x2000, 0x6000)) {
    const bool page = (shadow_ & (address < 0x4000 ? kNoHires1 : kNoHires2)) == 0;
    return aux ? (page && (shadow_ & kNoAuxHires) == 0) || (shadow_ & kNoSuper) == 0 : page;
  }
  return aux && in_range(address, 0x6000, 0xA000) && (shadow_ & kNoSuper) == 0;
}

// The Super Hi-Res screen lies in the two halves of the auxiliary bank byte by byte, so that the VGC reads two at once.
std::uint32_t Machine::linear(std::uint16_t address) const {
  if (in_range(address, 0x2000, 0xA000) && (video_.switches.new_video & 0xC0) != 0) {
    const std::uint32_t offset = address - 0x2000u;
    return kAux + (offset >> 1) + ((offset & 1) != 0 ? 0x6000u : 0x2000u);
  }
  return kAux + address;
}

void Machine::store_slow(std::uint32_t address, std::uint8_t value) {
  if (slow_[address] == value) {
    return;
  }
  const std::uint32_t a = address & 0xFFFF;
  if (in_range(a, 0x2000, 0xA000) || in_range(a, 0x0400, 0x0C00)) {
    video_.run_to(line_, cycle() + kDisplayLead);
  }
  slow_[address] = value;
}

void Machine::write_shadow(std::uint16_t address, bool aux, std::uint8_t value) {
  if (!shadowed(address, aux)) {
    return;
  }
  if (aux && (video_.switches.new_video & 1) != 0) {
    store_slow(linear(address), value);
  } else {
    store_slow(address, value);
  }
}

template <bool Effects>
std::uint8_t Machine::read_slow(std::uint16_t address, bool aux) {
  if (address < 0xC000) {
    if (aux) {
      return slow_[linear(address)];
    }
    return slow_[address + (auxiliary(address, false) ? kAux : 0)];
  }
  if (address < 0xD000) {
    return read_io<Effects>(address);
  }
  return card_read_ ? slow_[card_address(address, aux || alt_zero_page_)] : card_rom(address);
}

void Machine::write_slow(std::uint16_t address, bool aux, std::uint8_t value) {
  if (address < 0xC000) {
    if (aux) {
      store_slow(linear(address), value);
    } else {
      store_slow(address + (auxiliary(address, true) ? kAux : 0), value);
    }
  } else if (address < 0xD000) {
    write_io(address, value);
  } else if (card_write_) {
    store_slow(card_address(address, aux || alt_zero_page_), value);
  }
}

template <bool Effects>
std::uint8_t Machine::read_bus(std::uint32_t address) {
  const std::uint32_t bank = address >> 16;
  const auto a = static_cast<std::uint16_t>(address);
  if (bank < 2) {
    const bool aux = bank == 1;
    if (a < 0xC000) {
      return fast_[a + (aux || auxiliary(a, false) ? kAux : 0)];
    }
    if ((shadow_ & kNoIo) != 0) {
      return fast_[a + (aux || read_aux_ ? kAux : 0)];
    }
    if (a < 0xD000) {
      return read_io<Effects>(a);
    }
    return card_read_ ? fast_[card_address(a, aux || alt_zero_page_)] : card_rom(a);
  }
  if (bank < 0x80) {
    if ((speed_ & kShadowAllBanks) != 0 && (a & 0xF000) == 0xC000 && (shadow_ & kNoIo) == 0) {
      return read_io<Effects>(a);
    }
    const std::uint32_t place = populated(address);
    if (place < fast_.size()) {
      return fast_[place];
    }
    return rom3_ && card_mask_ != 0 ? 0xFF : static_cast<std::uint8_t>(bank); // the bank number is still on the bus
  }
  if ((bank & 0xFE) == 0xE0) {
    // The bank latch sends bank $E1 to the auxiliary side; without it both banks are the main one.
    return read_slow<Effects>(a, bank == 0xE1 && (video_.switches.new_video & 1) != 0);
  }
  if (bank >= (rom3_ ? 0xFCu : 0xFEu)) {
    return roms_.system[address - 0xFC0000];
  }
  return static_cast<std::uint8_t>(bank);
}

void Machine::write_bus(std::uint32_t address, std::uint8_t value) {
  const std::uint32_t bank = address >> 16;
  const auto a = static_cast<std::uint16_t>(address);
  if (bank < 2) {
    if (a < 0xC000) {
      const bool aux = bank == 1 || auxiliary(a, true);
      fast_[a + (aux ? kAux : 0)] = value;
      write_shadow(a, aux, value);
    } else if ((shadow_ & kNoIo) != 0) {
      fast_[a + (bank == 1 || write_aux_ ? kAux : 0)] = value;
    } else if (a < 0xD000) {
      write_io(a, value);
    } else if (card_write_) {
      fast_[card_address(a, bank == 1 || alt_zero_page_)] = value;
    }
    return;
  }
  if (bank < 0x80) {
    const std::uint32_t place = populated(address);
    if (place < fast_.size()) {
      fast_[place] = value;
    }
    if ((speed_ & kShadowAllBanks) != 0) {
      if ((a & 0xF000) == 0xC000 && (shadow_ & kNoIo) == 0) {
        write_io(a, value);
      } else {
        write_shadow(a, (bank & 1) != 0, value);
      }
    }
    return;
  }
  if ((bank & 0xFE) == 0xE0) {
    write_slow(a, bank == 0xE1 && (video_.switches.new_video & 1) != 0, value);
  }
}

std::uint8_t Machine::peek(std::uint32_t address) { return read_bus<false>(address & 0xFFFFFF); }

void Machine::poke(std::uint32_t address, std::uint8_t value) {
  address &= 0xFFFFFF;
  const std::uint32_t bank = address >> 16;
  const bool io = (address & 0xF000) == 0xC000 && (bank >= 0xE0 || (bank < 2 && (shadow_ & kNoIo) == 0));
  if (!io) {
    write_bus(address, value);
  }
}

// ---- interrupts ----

void Machine::raise(std::uint8_t source) {
  irq_sources_ |= source;
  cpu_.set_irq(true);
}

void Machine::lower(std::uint8_t source) {
  irq_sources_ &= static_cast<std::uint8_t>(~source);
  cpu_.set_irq(irq_sources_ != 0);
}

void Machine::clear_vgc_flags(std::uint8_t keep) {
  if ((keep & kSecondFlag) == 0) {
    vgc_ &= static_cast<std::uint8_t>(~kSecondFlag);
    lower(kIrqSecond);
  }
  if ((keep & kScanFlag) == 0) {
    vgc_ &= static_cast<std::uint8_t>(~kScanFlag);
    lower(kIrqScan);
  }
}

// ---- the I/O space ----

bool Machine::internal_rom(std::uint16_t address) const {
  if (internal_slots_) {
    return true;
  }
  if (address >= 0xC800) {
    return internal_c800_;
  }
  const int slot = (address >> 8) & 7;
  return slot == 3 ? !slot3_rom_ : ((slots_ >> slot) & 1) == 0;
}

template <bool Effects>
std::uint8_t Machine::read_io(std::uint16_t address) {
  if (address < 0xC080) {
    return read_switch<Effects>(static_cast<std::uint8_t>(address));
  }
  if (address < 0xC100) {
    const auto port = static_cast<std::uint8_t>(address);
    const std::uint8_t bus = floating_bus();
    const int slot = (port >> 4) & 7;
    if (slot == 0) {
      if constexpr (Effects) {
        language_card(port, false);
      }
      return bus;
    }
    if constexpr (Effects) {
      slot_motor(port);
    }
    if (slot == 6 && ((slots_ >> 6) & 1) == 0) {
      return Effects ? disks_.read(port & 15, access_) : disks_.peek(port & 15);
    }
    return bus;
  }
  const bool internal = internal_rom(address);
  if constexpr (Effects) {
    if ((address & 0xFF00) == 0xC300 && !slot3_rom_) {
      internal_c800_ = true;
    } else if (address == 0xCFFF) {
      internal_c800_ = false;
    }
  }
  if (internal) {
    return roms_.system[0x30000u + address - (rom_bank_ && !rom3_ ? 0x4000u : 0u)];
  }
  return floating_bus(); // the slots are empty
}

void Machine::write_io(std::uint16_t address, std::uint8_t value) {
  if (address < 0xC080) {
    write_switch(static_cast<std::uint8_t>(address), value);
    return;
  }
  if (address < 0xC100) {
    const auto port = static_cast<std::uint8_t>(address);
    const int slot = (port >> 4) & 7;
    if (slot == 0) {
      language_card(port, true);
      return;
    }
    slot_motor(port);
    if (slot == 6 && ((slots_ >> 6) & 1) == 0) {
      disks_.write(port & 15, value, access_);
    }
    return;
  }
  if ((address & 0xFF00) == 0xC300 && !slot3_rom_) {
    internal_c800_ = true;
  } else if (address == 0xCFFF) {
    internal_c800_ = false;
  }
}

// A disk controller's motor switch in slots 4 to 7 can slow the machine down ($C036's low bits).
void Machine::slot_motor(std::uint8_t port) {
  const int slot = (port >> 4) & 7;
  if (slot < 4) {
    return;
  }
  const auto bit = static_cast<std::uint8_t>(1u << (slot - 4));
  if ((port & 15) == 9) {
    motors_ |= bit;
  } else if ((port & 15) == 8) {
    motors_ &= static_cast<std::uint8_t>(~bit);
  }
  slow_mode_ = (speed_ & kSpeedFast) == 0 || (speed_ & motors_ & 0x0F) != 0;
}

void Machine::language_card(std::uint8_t port, bool write) {
  if ((port & 1) == 0) {
    card_prewrite_ = false;
    card_write_ = false;
  }
  // Two reads of an odd address enable writing; a write in between starts over.
  if (write) {
    card_prewrite_ = false;
  } else if ((port & 1) != 0) {
    if (card_prewrite_) {
      card_write_ = true;
    }
    card_prewrite_ = true;
  }
  card_read_ = (port & 3) == 0 || (port & 3) == 3;
  card_bank2_ = (port & 8) == 0;
}

template <class Change>
void Machine::change_video(int delay, Change&& change) {
  video_.run_to(line_, cycle() + delay);
  change(video_.switches);
}

int Machine::vertical_count() const {
  int line = line_;
  if (cycle() >= kFirstColumn + kColumns - kCounterLead) {
    ++line;
  }
  if (line < kTopBorder) {
    line += lines_;
  }
  line += 256 - kTopBorder;
  return line > 511 ? line - lines_ : line; // 256 follows 250 lines at 60 Hz, 200 at 50
}

// What an address with nothing behind it reads: the scanner's byte, or outside the picture and in the refresh cycles
// the last byte of the instruction itself.
std::uint8_t Machine::floating_bus() {
  int h = cycle() - kFirstColumn + 25 + kFloatingLead;
  if (h >= kLineCycles) {
    h -= kLineCycles;
  }
  int v = (line_ < kTopBorder ? line_ + lines_ : line_) - kTopBorder + (h < 25 - kFloatingLead ? 1 : 0);
  if (v >= lines_) {
    v -= lines_;
  }
  if (h < 5 || v > 199) {
    return program_byte_;
  }
  return video_.scanner_byte(h, v, lines_);
}

template <bool Effects>
std::uint8_t Machine::read_switch(std::uint8_t port) {
  const auto flag = [](bool on) { return static_cast<std::uint8_t>(on ? 0x80 : 0); };
  const auto& v = video_.switches;
  const std::uint8_t bus = floating_bus();
  const auto with_bus = [bus](bool on) { return static_cast<std::uint8_t>((bus & 0x7F) | (on ? 0x80 : 0)); };
  if constexpr (Effects) {
    if (port <= 0x10 || in_range(port, 0x24, 0x28)) {
      run_keys(access_);
      polled_ = true;
    } else if (in_range(port, 0x60, 0x68)) {
      polled_ = true;
    }
  }
  if (port < 0x10) {
    return keys_.read_key();
  }
  switch (port) {
  case 0x10: {
    const std::uint8_t key = keys_.read_key();
    if constexpr (Effects) {
      keys_.clear_strobe();
      set_irq(kIrqKeys, keys_.irq());
    }
    return static_cast<std::uint8_t>(keys_.any_key_down() | (key & 0x7F));
  }
  case 0x11:
    return flag(card_bank2_);
  case 0x12:
    return flag(card_read_);
  case 0x13:
    return flag(read_aux_);
  case 0x14:
    return flag(write_aux_);
  case 0x15:
    return flag(internal_slots_);
  case 0x16:
    return flag(alt_zero_page_);
  case 0x17:
    return flag(slot3_rom_);
  case 0x18:
    return flag(v.store80);
  case 0x19:
    return flag(blanking_);
  case 0x1A:
    return flag(v.text);
  case 0x1B:
    return flag(v.mixed);
  case 0x1C:
    return flag(v.page2);
  case 0x1D:
    return flag(v.hires);
  case 0x1E:
    return flag(v.alternate_set);
  case 0x1F:
    return flag(v.columns80);
  case 0x22:
    return v.text_colours;
  case 0x23:
    return static_cast<std::uint8_t>((vgc_ & 0x7F) | ((irq_sources_ & (kIrqScan | kIrqSecond)) != 0 ? 0x80 : 0));
  case 0x24:
  case 0x26: {
    const std::uint8_t value = port == 0x24 ? keys_.read_mouse(Effects) : keys_.read_data(Effects);
    if constexpr (Effects) {
      set_irq(kIrqKeys, keys_.irq());
    }
    return value;
  }
  case 0x25:
    return keys_.read_modifiers();
  case 0x27:
    return keys_.read_status(Effects);
  case 0x29:
    return v.new_video;
  case 0x2B:
    return v.language;
  case 0x2D:
    return slots_;
  case 0x2E:
  case 0x2F: {
    if constexpr (Effects) {
      clear_vgc_flags(static_cast<std::uint8_t>(~kScanFlag));
    }
    const int vertical = vertical_count();
    if (port == 0x2E) {
      return static_cast<std::uint8_t>(vertical >> 1);
    }
    int horizontal = cycle() - kFirstColumn + 25 + kCounterLead;
    if (horizontal >= kLineCycles) {
      horizontal -= kLineCycles;
    }
    if (horizontal > 0) {
      horizontal += 0x3F; // 0, then $40-$57 in blanking and $58-$7F in the picture
    }
    return static_cast<std::uint8_t>(horizontal | ((vertical & 1) != 0 ? 0x80 : 0));
  }
  case 0x31:
    return disks_.disk_register();
  case 0x33:
    return clock_data_;
  case 0x34:
    return static_cast<std::uint8_t>((clock_control_ & 0xF0) | v.border);
  case 0x35:
    return shadow_;
  case 0x36:
    return speed_;
  case 0x37:
    return dma_bank_;
  case 0x38:
  case 0x39:
  case 0x3A:
  case 0x3B: {
    const int channel = (port & 1) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
    if constexpr (Effects) {
      const std::uint8_t value = port < 0x3A ? serial_.read_control(channel, access_) : serial_.read_data(channel, access_);
      set_irq(kIrqSerial, serial_.irq());
      schedule();
      return value;
    }
    return serial_.peek_status(channel);
  }
  case 0x3C:
  case 0x3D:
  case 0x3E:
  case 0x3F:
    if constexpr (Effects) {
      const std::uint8_t value = sound_.read(port & 3, cycle_begin(), sound_sink());
      set_irq(kIrqSound, sound_.irq());
      return value;
    }
    return sound_.peek(port & 3);
  case 0x41:
    return blank_enables_;
  case 0x44: // AppleTalk's firmware looks for serial traffic here
  case 0x45:
    return 0;
  case 0x46:
    return static_cast<std::uint8_t>(blank_flags_ | (annunciator3_ ? 0x20 : 0) | (irq_sources_ != 0 ? 1 : 0));
  case 0x60: // button 3 reads the other way round
    return with_bus(!buttons_[3]);
  case 0x61:
    return with_bus(buttons_[0] || keys_.open_apple());
  case 0x62:
    return with_bus(buttons_[1] || keys_.option());
  case 0x63:
    return with_bus(buttons_[2]);
  case 0x64:
  case 0x65:
  case 0x66:
  case 0x67:
    return with_bus(access_ < paddle_ends_[port - 0x64u]);
  case 0x68:
    return static_cast<std::uint8_t>((alt_zero_page_ ? 0x80 : 0) | (v.page2 ? 0x40 : 0) | (read_aux_ ? 0x20 : 0) |
                                     (write_aux_ ? 0x10 : 0) | (card_read_ ? 0 : 0x08) | (card_bank2_ ? 0x04 : 0) |
                                     (rom_bank_ ? 0x02 : 0) | (internal_slots_ ? 0x01 : 0));
  default:
    break;
  }
  if (port >= 0x71) { // the ROM's interrupt entry points
    return roms_.system[0x3C000u + port - (rom_bank_ && !rom3_ ? 0x4000u : 0u)];
  }
  if constexpr (Effects) {
    touch_switch(port);
  }
  return bus;
}

// The switches that answer a read and a write alike.
void Machine::touch_switch(std::uint8_t port) {
  switch (port) {
  case 0x28:
    rom_bank_ = !rom_bank_; // ROM 03 keeps the bit but has no second bank
    break;
  case 0x30: {
    run_sound(access_);
    speaker_ = !speaker_;
    const int level = speaker_ ? sound_.volume() * kSpeakerLevel : 0;
    const int change = level - speaker_level_;
    speaker_level_ = level;
    sound_level(access_, left_ + change, right_ + change);
    break;
  }
  case 0x47:
    blank_flags_ &= static_cast<std::uint8_t>(~(kBlankFlag | kQuarterFlag));
    lower(kIrqBlank);
    lower(kIrqQuarter);
    break;
  case 0x50:
  case 0x51:
    change_video(3, [port](VideoSwitches& v) { v.text = (port & 1) != 0; });
    break;
  case 0x52:
  case 0x53:
    change_video(3, [port](VideoSwitches& v) { v.mixed = (port & 1) != 0; });
    break;
  case 0x54:
  case 0x55:
    change_video(2, [port](VideoSwitches& v) { v.page2 = (port & 1) != 0; });
    break;
  case 0x56:
  case 0x57:
    change_video(1, [port](VideoSwitches& v) { v.hires = (port & 1) != 0; });
    break;
  case 0x5E:
  case 0x5F:
    annunciator3_ = (port & 1) != 0;
    change_video(1, [port](VideoSwitches& v) { v.double_res = (port & 1) == 0; });
    break;
  case 0x70:
    for (std::size_t i = 0; i < paddles_.size(); ++i) {
      if (access_ >= paddle_ends_[i]) { // a running timer can't be started again
        paddle_ends_[i] = access_ + 120 + std::uint64_t{157} * paddles_[i];
      }
    }
    break;
  default:
    break;
  }
}

void Machine::write_switch(std::uint8_t port, std::uint8_t value) {
  const bool on = (port & 1) != 0;
  switch (port) {
  case 0x00:
  case 0x01:
    change_video(2, [on](VideoSwitches& v) { v.store80 = on; });
    break;
  case 0x02:
  case 0x03:
    read_aux_ = on;
    break;
  case 0x04:
  case 0x05:
    write_aux_ = on;
    break;
  case 0x06:
  case 0x07:
    internal_slots_ = on;
    break;
  case 0x08:
  case 0x09:
    alt_zero_page_ = on;
    break;
  case 0x0A:
  case 0x0B:
    slot3_rom_ = on;
    break;
  case 0x0C:
  case 0x0D:
    change_video(1, [on](VideoSwitches& v) { v.columns80 = on; });
    break;
  case 0x0E:
  case 0x0F:
    change_video(1, [on](VideoSwitches& v) { v.alternate_set = on; });
    break;
  case 0x10:
    run_keys(access_);
    keys_.clear_strobe();
    set_irq(kIrqKeys, keys_.irq());
    break;
  case 0x21:
    monochrome_ = value;
    break;
  case 0x22:
    change_video(0, [value](VideoSwitches& v) { v.text_colours = value; });
    break;
  case 0x23: // turning an interrupt off drops it, but its flag stays
    vgc_ = static_cast<std::uint8_t>((vgc_ & 0x70) | (value & 0x07));
    if ((value & kSecondEnable) == 0) {
      lower(kIrqSecond);
    }
    if ((value & kScanEnable) == 0) {
      lower(kIrqScan);
    }
    break;
  case 0x26:
    run_keys(access_);
    keys_.write_command(value);
    break;
  case 0x27:
    run_keys(access_);
    keys_.write_status(value);
    set_irq(kIrqKeys, keys_.irq());
    break;
  case 0x29:
    change_video(0, [value](VideoSwitches& v) { v.new_video = value & 0xE1; });
    break;
  case 0x2B:
    change_video(1, [value](VideoSwitches& v) { v.language = value & 0xF8; });
    break;
  case 0x2D:
    slots_ = value & 0xF6;
    break;
  case 0x31:
    disks_.set_register(value, access_);
    break;
  case 0x32:
    clear_vgc_flags(value);
    break;
  case 0x33:
    clock_data_ = value;
    break;
  case 0x34:
    write_clock_control(value);
    break;
  case 0x35:
    shadow_ = value;
    break;
  case 0x36:
    speed_ = value;
    slow_mode_ = (speed_ & kSpeedFast) == 0 || (speed_ & motors_ & 0x0F) != 0;
    break;
  case 0x37:
    dma_bank_ = value;
    break;
  case 0x38:
  case 0x39:
  case 0x3A:
  case 0x3B: {
    const int channel = on ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
    if (port < 0x3A) {
      serial_.write_control(channel, value, access_);
    } else {
      serial_.write_data(channel, value, access_);
    }
    set_irq(kIrqSerial, serial_.irq());
    schedule();
    break;
  }
  case 0x3C:
  case 0x3D:
  case 0x3E:
  case 0x3F:
    sound_.write(port & 3, value, cycle_begin(), sound_sink());
    sound_at_ = access_ + 16; // the write itself goes through at the DOC's next slot
    schedule();
    break;
  case 0x41: // turning one off drops the interrupt, but its flag stays
    blank_enables_ = value & 0x1F;
    if ((value & kQuarterFlag) == 0) {
      lower(kIrqQuarter);
    }
    if ((value & kBlankFlag) == 0) {
      lower(kIrqBlank);
    }
    break;
  case 0x68: {
    alt_zero_page_ = (value & 0x80) != 0;
    change_video(2, [value](VideoSwitches& v) { v.page2 = (value & 0x40) != 0; });
    read_aux_ = (value & 0x20) != 0;
    write_aux_ = (value & 0x10) != 0;
    card_read_ = (value & 0x08) == 0;
    card_bank2_ = (value & 0x04) != 0;
    rom_bank_ = (value & 0x02) != 0;
    internal_slots_ = (value & 0x01) != 0;
    break;
  }
  default:
    touch_switch(port);
    break;
  }
}

// The VGC clocks the clock chip's serial bus itself, a byte at a time, and its low bits are the border's colour.
void Machine::write_clock_control(std::uint8_t value) {
  clock_control_ = value & 0x6F;
  change_video(0, [value](VideoSwitches& v) { v.border = value & 0x0F; });
  if ((value & 0x80) != 0) {
    clock_.set_enabled(true);
    if ((value & 0x40) != 0) {
      clock_data_ = clock_.read_byte();
    } else {
      clock_.write_byte(clock_data_);
    }
  }
  if ((value & 0x20) == 0) {
    clock_.set_enabled(false);
  }
}

void Machine::sync_state(emu::StateArchive& archive) {
  archive.section("Apple IIGS", 1, [&] {
    cpu_.sync_state(archive);
    video_.sync_state(archive);
    keys_.sync_state(archive);
    sound_.sync_state(archive);
    disks_.sync_state(archive);
    serial_.sync_state(archive);
    clock_.sync_state(archive);
    synth_.sync_state(archive);
    archive.sync_array("FastRam", std::span(fast_));
    archive.sync_array("SlowRam", std::span(slow_));
    archive.sync("Now", now_);
    archive.sync("Access", access_);
    archive.sync("Refreshes", refreshes_);
    archive.sync("LineAt", line_at_);
    archive.sync("BlankingAt", blanking_at_);
    archive.sync("ControlAt", control_at_);
    archive.sync("SecondAt", second_at_);
    archive.sync("SoundAt", sound_at_);
    archive.sync("FrameStart", frame_start_);
    archive.sync("Seconds", seconds_);
    archive.sync("Line", line_);
    archive.sync("Lines", lines_);
    archive.sync("Frames", frames_);
    archive.sync("SlowMode", slow_mode_);
    archive.sync("InReset", in_reset_);
    archive.sync("AltZeroPage", alt_zero_page_);
    archive.sync("ReadAux", read_aux_);
    archive.sync("WriteAux", write_aux_);
    archive.sync("InternalSlots", internal_slots_);
    archive.sync("Slot3Rom", slot3_rom_);
    archive.sync("InternalC800", internal_c800_);
    archive.sync("CardRead", card_read_);
    archive.sync("CardBank2", card_bank2_);
    archive.sync("CardPrewrite", card_prewrite_);
    archive.sync("CardWrite", card_write_);
    archive.sync("RomBank", rom_bank_);
    archive.sync("Blanking", blanking_);
    archive.sync("Annunciator3", annunciator3_);
    archive.sync("Shadow", shadow_);
    archive.sync("Speed", speed_);
    archive.sync("Slots", slots_);
    archive.sync("Motors", motors_);
    archive.sync("DmaBank", dma_bank_);
    archive.sync("IrqSources", irq_sources_);
    archive.sync("BlankFlags", blank_flags_);
    archive.sync("BlankEnables", blank_enables_);
    archive.sync("Vgc", vgc_);
    archive.sync("ClockData", clock_data_);
    archive.sync("ClockControl", clock_control_);
    archive.sync("Monochrome", monochrome_);
    archive.sync("ProgramByte", program_byte_);
    archive.sync("Speaker", speaker_);
    archive.sync("SpeakerLevel", speaker_level_);
    archive.sync("Left", left_);
    archive.sync("Right", right_);
    archive.sync_array("Paddles", std::span(paddles_));
    archive.sync_array("PaddleEnds", std::span(paddle_ends_));
    archive.sync_array("Buttons", std::span(buttons_));
    if (archive.is_reading() && (line_ < 0 || line_ >= kLinesPal || lines_ < kLinesNtsc || lines_ > kLinesPal)) {
      throw emu::StateError("Apple IIGS raster position out of range");
    }
  });
  schedule();
}

} // namespace vitrine::cores::apple2gs
