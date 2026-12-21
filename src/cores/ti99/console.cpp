// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ti99/console.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::ti99 {
namespace {
using devices::Tms9918;

// Editor/Assembler manual, memory map. A5..A14 are incompletely
// decoded in the console. Bit 1 selects the second port of a pair.
enum Map {
  kLowRam = 0x2000,
  kPeripheral = 0x4000,
  kCartridge = 0x6000,
  kScratchpad = 0x8000,
  kSound = 0x8400,
  kVideoRead = 0x8800,
  kVideoWrite = 0x8c00,
  kSpeechRead = 0x9000,
  kSpeechWrite = 0x9400,
  kGromRead = 0x9800,
  kGromWrite = 0x9c00,
  kHighRam = 0xa000,
  kBlockMask = 0xfc00,
  kSecondPort = 2
};

// Console and PEB Technical Data pp.10-11, CRU bit numbers.
enum Pin {
  kClockMode = 0,
  kVideoInterrupt = 2,
  kTimerInterrupt = 3,
  kFirstRow = 3,
  kLastRow = 10,
  kParallel = 16,
  kColumn = 18,
  kAlphaLock = 21,
  kMotor = 22,
  kTapeOut = 25,
  kTapeIn = 27
};
constexpr int kTimerDivider = 64;
constexpr int kMultiplexerWait = 4;
constexpr int kGromSlot = 8192;
constexpr int kGromSize = 6144;
constexpr int kSoundHz = 3579545;
constexpr int kSoundDivider = 16;
constexpr int kSpeechHz = 640000;

std::vector<std::uint8_t> firmware(const emu::CoreCreateParams& params, const char* id, std::size_t size) {
  auto bytes = params.firmware ? params.firmware(id) : std::nullopt;
  if (!bytes || bytes->size() != size) {
    throw std::runtime_error(std::string("Missing or incorrect TI-99/4A firmware for ") + id);
  }
  return std::move(*bytes);
}
} // namespace

Console::Console(const emu::CoreCreateParams& params)
    : video_(params.sync_settings.get_string("model") == "PAL" ? Tms9918::Model::Tms9929A : Tms9918::Model::Tms9918A),
      expansion_(params.sync_settings.get_bool("ram32")) {
  const auto high = firmware(params, "ti99.high", 4096);
  const auto low = firmware(params, "ti99.low", 4096);
  for (std::size_t i = 0; i < high.size(); ++i) {
    monitor_[2 * i] = high[i];
    monitor_[2 * i + 1] = low[i];
  }
  const bool qi = params.sync_settings.get_string("model") == "QI";
  const char* ids[] = {qi ? "ti99.qi" : "ti99.grom0", video_.pal() ? "ti99.eu" : "ti99.grom1", "ti99.grom2"};
  for (int i = 0; i < 3; ++i) {
    const auto data = firmware(params, ids[i], kGromSize);
    std::copy(data.begin(), data.end(), grom_.begin() + i * kGromSlot);
    // The fourth 2K selects both upper banks (TMC0430 behaviour
    // described in tmc0430.cpp). Their outputs combine on the bus.
    constexpr int kBank = 2048;
    for (int offset = 0; offset < kBank; ++offset) {
      grom_[i * kGromSlot + kGromSize + offset] = data[kBank + offset] | data[2 * kBank + offset];
    }
  }
  if (params.sync_settings.get_bool("speech") && params.firmware) {
    auto first = params.firmware("ti99.speech1");
    const auto second = params.firmware("ti99.speech2");
    if (first && second && first->size() == 16384 && second->size() == 16384) {
      first->insert(first->end(), second->begin(), second->end());
      // The sidecar's voice synthesis processor is the CD2501E (TMS5200), not the TMS5220 (speechsyn.cpp).
      speech_.emplace(std::move(*first), devices::Tms5220::Variant::kTms5200);
    }
  }
  synth_.set_rates(kCpuHz, emu::kAudioSampleRate);
  if (params.sync_settings.get_bool("disk")) {
    disk_ = std::make_unique<DiskCard>(params);
  }
  reset(true);
}

void Console::reset(bool power) {
  interrupt_taken_ = false;
  if (cartridge_) {
    cartridge_->bank_ = 0;
  }
  if (power) {
    ram_.fill(0);
    scratchpad_.fill(0);
    cycles_ = 0;
    frame_base_ = 0;
    sound_tick_ = 0;
    speech_clock_ = 0;
    speech_level_ = 0;
    synth_.clear();
    video_.power_on();
    frame_end_ = video_.frame_dots();
    cpu_.program_counter_ = 0;
    cpu_.workspace_pointer_ = 0;
  } else {
    video_.reset();
  }
  sound_.reset(false);
  tape_.reset();
  if (disk_) {
    disk_->reset(cycles_);
  }
  if (speech_) {
    speech_->reset();
    speech_->set_lines(3);
  }
  enabled_ = 0;
  pins_ = 0xffff;
  clock_mode_ = false;
  timer_pending_ = false;
  interval_ = 0;
  counter_ = 0;
  latch_ = 0;
  timer_tick_ = cycles_ / kTimerDivider;
  grom_select_ = 0;
  second_write_ = false;
  grom_address_ = 0;
  buffer_ = 0;
  const int elapsed = cpu_.reset();
  cycles_ += elapsed;
}

std::int64_t Console::dots() const {
  // The VDP divides the colour crystal by two.
  return cycles_ * (video_.pal() ? 10687500 : 10738635) / (2 * kCpuHz);
}

// The sidecar's CD2501E (TMS5200) uses the TMS6100 serial bus and runs at 640 kHz
// (speechsyn.cpp); the shared device is configured with the CD2501E/TMS5200 tables.
void Console::speech_to(std::int64_t cycle) {
  if (!speech_) {
    return;
  }
  const auto end = cycle * kSpeechHz / kCpuHz;
  while (speech_clock_ < end) {
    ++speech_clock_;
    speech_->io_clock();
    if (speech_clock_ % devices::Tms5220::kClockDivider == 0) {
      const int level = speech_->sample() / 2;
      const auto time = speech_clock_ * kCpuHz / kSpeechHz - frame_base_;
      synth_.add_delta(static_cast<std::uint32_t>(time), level - speech_level_, level - speech_level_);
      speech_level_ = level;
    }
  }
}

std::uint8_t Console::speech_access(bool writing, std::uint8_t data) {
  if (!speech_) {
    return 0;
  }
  speech_to(cycles_);
  speech_->set_lines(writing ? 2 : 1); // /WS or /RS
  if (writing) {
    speech_->data_w(data);
  }
  // READY holds the multiplexer while the FIFO is full.
  while (speech_->io_pending()) {
    cycles_ += 5;
    speech_to(cycles_);
  }
  const auto result = speech_->status_r();
  speech_->set_lines(3);
  return result;
}

void Console::sound_to(std::int64_t cycle) {
  speech_to(cycle);
  while (sound_tick_ * kCpuHz * kSoundDivider < cycle * kSoundHz) {
    const auto time = sound_tick_ * kCpuHz * kSoundDivider / kSoundHz - frame_base_;
    sound_.tick(false, 0, synth_, static_cast<std::uint32_t>(time));
    ++sound_tick_;
  }
}

bool Console::ram_access(std::uint16_t address) const {
  return expanded(address) || (address & kBlockMask) == kScratchpad ||
         (cartridge_ && cartridge_->mini_ && address >= Cartridge::kRamBase && address < kScratchpad);
}

bool Console::expanded(std::uint16_t address) const {
  return expansion_ && ((address >= kLowRam && address < kPeripheral) || address >= kHighRam);
}

std::uint8_t Console::peek(std::uint64_t address) const {
  const auto location = static_cast<std::uint16_t>(address);
  if (location < kLowRam) {
    return monitor_[location];
  }
  if (disk_ && disk_->selected() && location >= kPeripheral && location < kCartridge) {
    return disk_->peek(location);
  }
  if (cartridge_ && location >= kCartridge && location < kScratchpad) {
    return cartridge_->read(location);
  }
  if ((location & kBlockMask) == kScratchpad) {
    return scratchpad_[location & 0xff];
  }
  if (expanded(location)) {
    return ram_[location < kPeripheral ? location - kLowRam : location - kScratchpad];
  }
  return 0;
}

void Console::poke(std::uint64_t address, std::uint8_t value) {
  const auto location = static_cast<std::uint16_t>(address);
  if (cartridge_ && location >= kCartridge && location < kScratchpad) {
    cartridge_->write(location, value);
    return;
  }
  if ((location & kBlockMask) == kScratchpad) {
    scratchpad_[location & 0xff] = value;
  } else if (expanded(location)) {
    ram_[location < kPeripheral ? location - kLowRam : location - kScratchpad] = value;
  }
}

void Console::wait(std::uint16_t address) {
  // The data multiplexer makes two byte transfers for every external word.
  if (address >= kLowRam && (address & kBlockMask) != kScratchpad) {
    cycles_ += kMultiplexerWait;
  }
}

void Console::grom_wait(int edges) {
  // GROMCLK is the VDP crystal divided by 24. GREADY spans the
  // next edge and three full periods on a read (tmc0430.cpp timing
  // notes). The low address write starts its prefetch one edge sooner.
  constexpr int kDotsPerGromClock = 12;
  const auto release = (dots() / kDotsPerGromClock + edges) * kDotsPerGromClock;
  const auto crystal = video_.pal() ? 10687500 : 10738635;
  cycles_ = (release * 2 * kCpuHz + crystal - 1) / crystal;
}

void Console::prefetch() {
  // TMC0430: only the low 13 counter bits advance within one chip.
  buffer_ =
      cartridge_ && grom_address_ >= kCartridge ? cartridge_->grom_[grom_address_ - kCartridge] : grom_[grom_address_];
  grom_address_ = static_cast<std::uint16_t>(grom_select_ | ((grom_address_ + 1) & 0x1fff));
  second_write_ = false;
}

std::uint16_t Console::read(std::uint16_t address, bool fetch) {
  wait(address);
  if (disk_ && disk_->selected() && address >= DiskCard::kRegisterRead && address < kCartridge) {
    disk_->run_to(cycles_);
    return static_cast<std::uint16_t>((disk_->read(address) << 8) | disk_->peek(address + 1));
  }
  if (!fetch && access_hook_ && ram_access(address)) {
    access_hook_(address, false);
  }
  const bool second = (address & kSecondPort) != 0;
  switch (address & kBlockMask) {
  case kSpeechRead:
    return static_cast<std::uint16_t>(speech_access(false, 0) << 8);
  case kVideoRead:
    return static_cast<std::uint16_t>((second ? video_.read_status(dots()) : video_.read_data(dots())) << 8);
  case kGromRead: {
    grom_wait(4);
    if (second) {
      // The visible address is already one byte beyond the buffered byte.
      second_write_ = false;
      // Destructive read (Bunyard, Hardware Manual section 2.5.3).
      const auto high = static_cast<std::uint16_t>(grom_address_ & 0xff00);
      grom_address_ = static_cast<std::uint16_t>((grom_address_ & 0xff) * 0x101);
      return high;
    }
    const auto data = buffer_;
    prefetch();
    return static_cast<std::uint16_t>(data << 8);
  }
  default:
    return static_cast<std::uint16_t>((peek(address) << 8) | peek(address + 1));
  }
}

void Console::write(std::uint16_t address, std::uint16_t value) {
  wait(address);
  if (disk_ && disk_->selected() && address >= kPeripheral && address < kCartridge) {
    disk_->run_to(cycles_);
    disk_->write(address, static_cast<std::uint8_t>(value >> 8));
    disk_->write(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value & 0xff));
    return;
  }
  if (access_hook_ && ram_access(address)) {
    access_hook_(address, true);
  }
  const auto data = static_cast<std::uint8_t>(value >> 8);
  const bool second = (address & kSecondPort) != 0;
  if (port_hook_ && address >= kSound && address < kHighRam) {
    port_hook_(address, data);
  }
  switch (address & kBlockMask) {
  case kSpeechWrite:
    speech_access(true, data);
    break;
  case kSound:
    sound_to(cycles_);
    sound_.write_byte(data);
    break;
  case kVideoWrite:
    if (second) {
      video_.write_control(data, dots());
    } else {
      video_.write_data(data, dots());
    }
    break;
  case kGromWrite:
    grom_wait(second && second_write_ ? 3 : 4);
    // Address pairs arrive high first. A data write still clocks the ROM.
    if (second) {
      grom_address_ = static_cast<std::uint16_t>((grom_address_ << 8) | data);
      grom_select_ = grom_address_ & 0xe000;
      second_write_ = !second_write_;
      if (!second_write_) {
        prefetch();
      }
    } else {
      prefetch();
    }
    break;
  default:
    poke(address, data);
    poke(address + 1, static_cast<std::uint8_t>(value));
    break;
  }
}

void Console::timer_to_now() {
  const auto tick = cycles_ / kTimerDivider;
  const auto elapsed = tick - timer_tick_;
  timer_tick_ = tick;
  // Clock mode freezes the read latch only. A zero reload suppresses
  // IRQs but the 14-bit counter free-runs (tms9901.cpp clock notes).
  if (interval_ == 0) {
    counter_ = static_cast<std::uint16_t>((counter_ - elapsed) & 0x3fff);
    return;
  }
  if (elapsed >= counter_) {
    timer_pending_ = true;
    counter_ = static_cast<std::uint16_t>(interval_ - (elapsed - counter_) % interval_);
  } else {
    counter_ = static_cast<std::uint16_t>(counter_ - elapsed);
  }
}

bool Console::cru_read(int bit) {
  if (disk_ && (bit & 0xf80) == DiskCard::kCruBase) {
    disk_->run_to(cycles_);
    return disk_->cru_read(bit);
  }
  if (bit >= 0x400) {
    return true;
  }
  bit &= 31;
  if (bit == kClockMode) {
    return clock_mode_;
  }
  if (clock_mode_ && bit == 15) {
    timer_to_now();
    return !interrupt_request(); // /INTREQ in clock mode
  }
  if (clock_mode_ && bit < 15) {
    return (latch_ & (1 << (bit - 1))) != 0;
  }
  if (bit == kVideoInterrupt) {
    return !video_.interrupt();
  }
  if (bit >= kFirstRow && bit <= kLastRow) {
    polled_ = true;
    const int column = (pins_ >> (kColumn - kParallel)) & 7;
    const int row = bit - kFirstRow;
    // P5 strobes ALPHA LOCK onto the same line as FCTN.
    if (row == 4 && alpha_lock_ && (pins_ & (1 << (kAlphaLock - kParallel))) == 0) {
      return false;
    }
    return (rows_[column] & (1 << row)) == 0;
  }
  if (bit == kTapeIn || bit == 11) {
    return tape_.input(cycles_);
  }
  if (bit >= kParallel) {
    return (pins_ & (1 << (bit - kParallel))) != 0;
  }
  return true;
}

void Console::cru_write(int bit, bool value) {
  if (disk_ && (bit & 0xf80) == DiskCard::kCruBase) {
    disk_->run_to(cycles_);
    disk_->cru_write(bit, value);
    return;
  }
  if (bit >= 0x400) {
    return;
  }
  bit &= 31;
  timer_to_now();
  if (bit == kClockMode) {
    if (value && !clock_mode_) {
      latch_ = counter_;
    }
    clock_mode_ = value;
    return;
  }
  if (clock_mode_ && bit < kParallel) {
    if (bit == 15) {
      if (!value) {
        enabled_ = 0;
        pins_ = 0xffff;
      }
    } else {
      const int mask = 1 << (bit - 1);
      interval_ = static_cast<std::uint16_t>(value ? interval_ | mask : interval_ & ~mask);
      counter_ = interval_;
    }
    return;
  }
  if (bit < kParallel) {
    // A write to INT3 acknowledges the interval timer.
    if (bit == kTimerInterrupt) {
      timer_pending_ = false;
    }
    enabled_ = static_cast<std::uint16_t>(value ? enabled_ | (1 << bit) : enabled_ & ~(1 << bit));
  } else {
    const int mask = 1 << (bit - kParallel);
    if (bit == kMotor) {
      tape_.motor(value, cycles_);
    }
    if (bit == kTapeOut) {
      tape_.output(value, cycles_);
    }
    pins_ = static_cast<std::uint16_t>(value ? pins_ | mask : pins_ & ~mask);
  }
}

bool Console::interrupt_request() const {
  return (video_.interrupt() && (enabled_ & (1 << kVideoInterrupt)) != 0) ||
         (interval_ != 0 && timer_pending_ && (enabled_ & (1 << kTimerInterrupt)) != 0);
}

bool Console::instruction_ready() {
  if (disk_ && disk_->waiting(cycles_)) {
    cycles_ += 4;
    return false;
  }
  video_.run_to(dots());
  timer_to_now();
  // The console ties the CPU's interrupt code inputs to level one.
  // A wait or an interrupt acknowledge does not fetch an opcode. Only
  // report the first actual instruction in the handler to the debugger.
  if (interrupt_request() && !cpu_.inhibit_ && (cpu_.status_ & cpu_.kInterruptMask) != 0) {
    const int elapsed = cpu_.step(1);
    cycles_ += elapsed;
    interrupt_taken_ = true;
    return false;
  }
  if (cpu_.idle_) {
    cycles_ += 2;
    return false;
  }
  return true;
}

void Console::sync_state(emu::StateArchive& archive) {
  if (disk_) {
    disk_->sync_state(archive);
  }
  cpu_.sync_state(archive);
  archive.sync("interrupt_taken", interrupt_taken_);
  tape_.sync_state(archive);
  video_.sync_state(archive);
  sound_.sync_state(archive);
  if (speech_) {
    archive.section("speech", 1, [&] {
      archive.sync("clock", speech_clock_);
      archive.sync("level", speech_level_);
      speech_->sync_state(archive);
    });
  }
  synth_.sync_state(archive);
  archive.sync_array("scratchpad", std::span(scratchpad_));
  archive.sync_array("ram", std::span(ram_));
  archive.sync("cycles", cycles_);
  archive.sync("frame_base", frame_base_);
  archive.sync("frame_end", frame_end_);
  archive.sync("sound_tick", sound_tick_);
  archive.sync("grom_address", grom_address_);
  archive.sync("buffer", buffer_);
  archive.sync("second_write", second_write_);
  archive.sync("grom_select", grom_select_);
  archive.sync("pins", pins_);
  archive.sync("enabled", enabled_);
  archive.sync("clock_mode", clock_mode_);
  archive.sync("timer_pending", timer_pending_);
  archive.sync("interval", interval_);
  archive.sync("counter", counter_);
  archive.sync("latch", latch_);
  archive.sync("timer_tick", timer_tick_);
}

} // namespace vitrine::cores::ti99
