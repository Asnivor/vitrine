// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc88va.cpp (the memory map, the ports, and what is wired to what)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc88va/board.h"

#include <algorithm>
#include <climits>
#include <utility>

#include "common/least.h"

namespace vitrine::cores::pc88va {
namespace {

// The window at A0000 shows one of these.
constexpr std::uint32_t kWindow = 0xA0000;
constexpr std::uint32_t kLowRom = 0xE0000;
constexpr std::uint32_t kHighRom = 0xF0000;
constexpr int kTextBank = 1;
constexpr int kGraphicsBank = 4;
constexpr int kKanjiBank = 8;
constexpr int kCharacterBank = 9;
constexpr int kDictionaryBank = 12;

// Bank 1 has 64 KB of text memory, and nothing may answer behind it: N88 BASIC 3.0 looks for the end of memory by writing
// at 9FFF0, BFFF0 and DFFF0, and would put its stack in the window.
constexpr std::size_t kTextBankBytes = Video::kTextBytes;
constexpr std::size_t kUserCharacterBytes = 0x4000;
constexpr std::size_t kSwitches = 0x1FC0;
constexpr std::uint32_t kUserCharacters = 0x10000; // in bank 9
constexpr std::size_t kFont8 = 0x40000;            // in the character ROM

constexpr int kSinglePlane = 0x1000; // port 152

// The interrupts.
constexpr int kTimerInterrupt = 0;
constexpr int kKeyboardInterrupt = 1;
constexpr int kRetraceInterrupt = 2;
constexpr int kSlave = 7;
constexpr int kGraphicsInterrupt = 0; // the second controller's
constexpr int kDiskInterrupt = 3;
constexpr int kSoundInterrupt = 4;
constexpr int kIntervalInterrupt = 5;

constexpr int kDiskChannel = 2;
// A byte's transfer, from the V50's data sheet: the bus's four clocks.
constexpr int kDmaClocks = 4;

// The processor's own registers, from FFF0.
constexpr std::size_t kTimerClock = 0x0;
constexpr std::size_t kSerialPlace = 0x8;
constexpr std::size_t kTimerPlace = 0x9;
constexpr std::size_t kInterruptPlace = 0xA;
constexpr std::size_t kDmaPlace = 0xB;
constexpr std::size_t kHighPlace = 0xC;
constexpr std::size_t kEnabled = 0xD;

constexpr int kPpiControl = 3;
constexpr int kPpiMode = 0x92; // what the BIOS writes: A and B are inputs

constexpr int kBeeperOff = 0x08;      // the 8255's port C
constexpr int kSoundMasked = 0x80;    // port 32
constexpr int kIntervalOn = 0x80;     // port 1A8
constexpr int kMouseStrobe = 0x40;    // port 40

constexpr std::int64_t kLongestFrame = 32 * kMillisecond;
constexpr std::int64_t kShortestFrame = 12 * kMillisecond;

Sgp::Memory sgp_memory(std::vector<std::uint8_t>& ram, const RomSet& roms, std::vector<std::uint8_t>& characters,
                       std::vector<std::uint8_t>& text, GraphicsMemory& graphics) {
  return {ram, roms.font, characters, std::span(text).first(Video::kTextBytes), graphics.bytes()};
}

} // namespace

Board::Board(const Options& options, RomSet roms, emu::ControllerDefinition& controller)
    : options_(options), roms_(std::move(roms)), ram_(options.ram_bytes), text_(kTextBankBytes),
      user_characters_(kUserCharacterBytes),
      video_(std::span(text_).first(Video::kTextBytes), std::as_const(graphics_).bytes(), roms_.font, user_characters_),
      sgp_(sgp_memory(ram_, roms_, user_characters_, text_, graphics_)), keyboard_(controller),
      sound_(roms_.rhythm, options.mouse, controller), disks_(roms_.disk_unit) {
  calendar_.set(options_.clock_start);
}

std::span<std::uint8_t> Board::switches() { return std::span(user_characters_).subspan(kSwitches, kSwitchBytes); }

std::span<const std::uint8_t> Board::switches() const {
  return std::span(user_characters_).subspan(kSwitches, kSwitchBytes);
}

void Board::power_on() {
  std::ranges::fill(ram_, std::uint8_t{0});
  std::ranges::fill(text_, std::uint8_t{0});
  std::ranges::fill(graphics_.bytes(), std::uint8_t{0});
  started_ = false;
  reset();
}

void Board::reset() {
  waits_ = 0;
  graphics_.reset();
  write_memory_map(0x4100);
  placement_.fill(0);
  misc_control_ = 0;
  strobes_ = 0;
  calendar_pins_ = 0;
  interval_control_ = 0;
  interval_time_ = INT64_MAX;
  switches_writable_ = false;
  master_pic_.reset();
  slave_pic_.reset();
  dma_.reset();
  timer_.reset();
  for (int channel = 0; channel < 3; ++channel) {
    timer_.gate(channel, true);
  }
  timer_time_ = now_;
  system_ppi_.reset();
  system_ppi_.write(kPpiControl, kPpiMode);
  system_ppi_.write(2, 0xFF);
  video_.reset(now_, options_.high_scan);
  sgp_.reset();
  keyboard_.reset(now_);
  sound_.reset(now_);
  disks_.reset(now_);
  update_beeper();
  update_requests();
  schedule();
}

// ---- time ----

void Board::begin_frame(const emu::InputFrame& input) {
  frame_start_ = now_;
  frame_over_ = false;
  polled_ = false;
  keyboard_.update(input);
  sound_.update(input, now_);
  schedule();
}

std::span<const std::int16_t> Board::end_frame() {
  calendar_.advance(now_ - frame_start_, kTicksPerSecond);
  const auto samples = sound_.end_frame(now_);
  schedule();
  return samples;
}

bool Board::take_polled() {
  const bool sound_polled = sound_.take_polled();
  const bool polled = polled_ || sound_polled;
  polled_ = false;
  return polled;
}

void Board::run_events() {
  const std::int64_t target = now_;
  while (next_event_ <= target) {
    now_ = next_event_;
    if (video_.next_event() <= now_) {
      video_.run_to(now_);
      if (video_.take_retrace()) {
        master_pic_.set_request(kRetraceInterrupt, false);
        master_pic_.set_request(kRetraceInterrupt, true);
      }
    }
    if (timer_event_ <= now_) {
      catch_up_timer();
      update_beeper();
    }
    if (disks_.next_event() <= now_) {
      disks_.run_to(now_);
      run_dma();
    }
    if (sgp_.next_event() <= now_) {
      sgp_.run_to(now_);
    }
    if (keyboard_.next_event() <= now_ && keyboard_.run_to(now_)) {
      master_pic_.set_request(kKeyboardInterrupt, false);
      master_pic_.set_request(kKeyboardInterrupt, true);
    }
    if (interval_time_ <= now_) {
      interval_time_ += kTicksPerSecond / (120 >> (interval_control_ & 3));
      slave_pic_.set_request(kIntervalInterrupt, false);
      slave_pic_.set_request(kIntervalInterrupt, true);
    }
    if (sound_.next_event() <= now_) {
      sound_.run_to(now_);
    }
    const std::int64_t elapsed = now_ - frame_start_;
    if ((video_.fields() != field_ && elapsed >= kShortestFrame) || elapsed >= kLongestFrame) {
      field_ = video_.fields();
      frame_over_ = true;
    }
    update_requests();
    schedule();
  }
  now_ = target;
}

void Board::schedule() {
  const int clocks = std::min(timer_.clocks_to_change(0), timer_.clocks_to_change(1));
  timer_event_ = clocks == INT_MAX ? INT64_MAX : timer_time_ + clocks * timer_ticks();
  // Once a frame is over its limit no longer counts: the host is about to start the next.
  const std::int64_t limit = frame_over_ ? INT64_MAX : frame_start_ + kLongestFrame;
  next_event_ = least(video_.next_event(), timer_event_, disks_.next_event(), sgp_.next_event(), keyboard_.next_event(),
                      interval_time_, sound_.next_event(), limit);
}

// ---- the processor's own devices ----

// Bits 2 to 4 of FFF0 choose, for each timer, a clock of its own; the BIOS leaves them all with the processor's,
// divided. On this machine the two are the same speed.
std::int64_t Board::timer_ticks() const { return kProcessorTicks * (2 << (placement_[kTimerClock] & 3)); }

void Board::catch_up_timer() {
  const std::int64_t clocks = (now_ - timer_time_) / timer_ticks();
  if (clocks > 0) {
    timer_time_ += clocks * timer_ticks();
    for (int channel = 0; channel < 3; ++channel) {
      timer_.clock(channel, static_cast<int>(clocks));
    }
  }
}

void Board::update_beeper() {
  sound_.set_beeper((system_ppi_.port_c_latch() & kBeeperOff) == 0 && timer_.output(1), now_);
}

Board::OnChipPort Board::on_chip(int port) const {
  const int low = port & 0xFF;
  const int enabled = placement_[kEnabled];
  if (port >> 8 != placement_[kHighPlace]) {
    return {};
  }
  // The timers, the interrupt controller and the serial line are on the low half of the bus.
  const auto offset = [&](std::size_t place, int bytes) {
    const int at = low - (placement_[place] & ~(bytes - 1) & 0xFF);
    return at >= 0 && at < bytes ? at : -1;
  };
  if (const int at = offset(kDmaPlace, 16); (enabled & 1) != 0 && at >= 0) {
    return {OnChip::Dma, at};
  }
  if (const int at = offset(kInterruptPlace, 4); (enabled & 2) != 0 && at >= 0 && (at & 1) == 0) {
    return {OnChip::Interrupts, at >> 1};
  }
  if (const int at = offset(kTimerPlace, 8); (enabled & 4) != 0 && at >= 0 && (at & 1) == 0) {
    return {OnChip::Timer, at >> 1};
  }
  if (const int at = offset(kSerialPlace, 8); (enabled & 8) != 0 && at >= 0 && (at & 1) == 0) {
    return {OnChip::Serial, at >> 1};
  }
  return {};
}

std::uint8_t Board::read_on_chip(OnChipPort port) {
  switch (port.device) {
  case OnChip::Dma:
    return dma_.read(port.reg);
  case OnChip::Interrupts:
    return master_pic_.read(port.reg);
  case OnChip::Timer:
    catch_up_timer();
    return timer_.read(port.reg);
  case OnChip::Serial: // nothing is attached: ready to send, and nothing has come
    return port.reg == 1 ? 0x01 : 0x00;
  case OnChip::None:
    break;
  }
  return 0xFF;
}

void Board::write_on_chip(OnChipPort port, std::uint8_t value) {
  switch (port.device) {
  case OnChip::Dma:
    dma_.write(port.reg, value);
    run_dma();
    break;
  case OnChip::Interrupts:
    master_pic_.write(port.reg, value);
    break;
  case OnChip::Timer:
    catch_up_timer();
    timer_.write(port.reg, value);
    update_beeper();
    break;
  case OnChip::Serial:
  case OnChip::None:
    break;
  }
}

// The disks' transfers, a byte at a time. The processor loses the bus for as long.
void Board::run_dma() {
  while (disks_.data_request() && dma_.enabled(kDiskChannel)) {
    const auto transfer = dma_.take(kDiskChannel);
    if (!transfer) {
      break;
    }
    using Direction = devices::Upd71071::Direction;
    if (transfer->direction == Direction::FromMemory) {
      disks_.dma_write(read8(transfer->address));
    } else {
      const std::uint8_t value = disks_.dma_read();
      if (transfer->direction == Direction::ToMemory) {
        write8(transfer->address, value);
      }
    }
    if (transfer->last) {
      disks_.terminal_count();
    }
    waits_ += kDmaClocks;
  }
}

void Board::update_requests() {
  master_pic_.set_request(kTimerInterrupt, timer_.output(0));
  slave_pic_.set_request(kGraphicsInterrupt, sgp_.interrupt());
  if (disks_.take_new_interrupt()) {
    slave_pic_.set_request(kDiskInterrupt, false);
  }
  slave_pic_.set_request(kDiskInterrupt, disks_.interrupt());
  slave_pic_.set_request(kSoundInterrupt, (misc_control_ & kSoundMasked) == 0 && sound_.interrupt());
  update_interrupt();
}

void Board::update_interrupt() {
  master_pic_.set_request(kSlave, slave_pic_.interrupt());
  interrupt_level_ = master_pic_.interrupt();
}

std::uint8_t Board::acknowledge_interrupt() {
  std::uint8_t vector = master_pic_.inta();
  if (master_pic_.cascade() == kSlave) {
    vector = slave_pic_.inta();
  }
  update_interrupt();
  return vector;
}

// ---- memory ----

void Board::write_memory_map(int value) {
  memory_map_ = value;
  graphics_.select_single_plane((value & kSinglePlane) != 0);
}

const std::uint8_t* Board::high_byte(std::uint32_t address) const {
  if (address >= kHighRom) {
    // Only the machine's own two banks are there.
    const std::size_t bank = (memory_map_ & 0x10) != 0 ? 0x10000 : 0;
    return (memory_map_ & 0xE0) == 0 ? &roms_.high[bank + address - kHighRom] : nullptr;
  }
  if (address >= kLowRom) {
    return &roms_.low[static_cast<std::size_t>(memory_map_ & 15) * 0x10000 + address - kLowRom];
  }
  if (address < kWindow) {
    return nullptr; // RAM that isn't fitted
  }
  const std::uint32_t offset = address - kWindow;
  switch (window_bank()) {
  case kTextBank:
    return offset < kTextBankBytes ? &text_[offset] : nullptr;
  case kKanjiBank:
    return &roms_.font[offset];
  case kCharacterBank:
    if (offset < kUserCharacters) {
      return &roms_.font[kFont8 + offset];
    }
    return offset - kUserCharacters < kUserCharacterBytes ? &user_characters_[offset - kUserCharacters] : nullptr;
  case kDictionaryBank:
  case kDictionaryBank + 1:
    return &roms_.dictionary[static_cast<std::size_t>(window_bank() - kDictionaryBank) * 0x40000 + offset];
  default:
    return nullptr;
  }
}

std::uint8_t Board::read_high(std::uint32_t address) {
  if (address >= kWindow && address < kLowRom && window_bank() == kGraphicsBank) {
    return graphics_.read(address - kWindow);
  }
  const std::uint8_t* byte = high_byte(address);
  return byte != nullptr ? *byte : std::uint8_t{0xFF};
}

void Board::write_high(std::uint32_t address, std::uint8_t value) {
  if (address < kWindow || address >= kLowRom) {
    return;
  }
  const std::uint32_t offset = address - kWindow;
  switch (window_bank()) {
  case kTextBank:
    if (offset < kTextBankBytes) {
      text_[offset] = value;
    }
    break;
  case kGraphicsBank:
    graphics_.write(offset, value);
    break;
  case kCharacterBank:
    if (offset >= kUserCharacters && offset - kUserCharacters < kUserCharacterBytes) {
      const std::size_t at = offset - kUserCharacters;
      const bool is_switch = at >= kSwitches && at < kSwitches + kSwitchBytes;
      if (!is_switch || switches_writable_) {
        user_characters_[at] = value;
      }
    }
    break;
  default:
    break;
  }
}

std::uint8_t Board::peek(std::uint32_t address) const {
  address &= 0xFFFFF;
  if (address < ram_.size()) {
    return ram_[address];
  }
  if (address >= kWindow && address < kLowRom && window_bank() == kGraphicsBank) {
    return graphics_.bytes()[address - kWindow];
  }
  const std::uint8_t* byte = high_byte(address);
  return byte != nullptr ? *byte : std::uint8_t{0xFF};
}

void Board::poke(std::uint32_t address, std::uint8_t value) {
  address &= 0xFFFFF;
  if (address < ram_.size()) {
    ram_[address] = value;
  } else if (address >= kWindow && address < kLowRom && window_bank() == kGraphicsBank) {
    graphics_.bytes()[address - kWindow] = value;
  } else {
    write_high(address, value);
  }
}

int Board::take_waits(std::uint32_t address) {
  // The display has most of the video memory's time. How long the processor waits isn't known: a clock is a guess.
  const bool video = address >= kWindow && address < kLowRom;
  return std::exchange(waits_, 0) + (video ? 1 : 0);
}

// ---- ports ----

std::uint8_t Board::in8(int port) {
  if (port >= 0xFFF0) {
    return placement_[static_cast<std::size_t>(port & 15)];
  }
  if (const OnChipPort own = on_chip(port); own.device != OnChip::None) {
    const std::uint8_t value = read_on_chip(own);
    update_requests();
    schedule();
    return value;
  }
  if (port < 0x10) {
    polled_ = true;
    return keyboard_.read_matrix(port);
  }
  if (Video::has_port(port)) {
    return video_.read_port(port);
  }
  if (port >= 0x500 && port < 0x508) {
    return sgp_.read(port & 7);
  }
  if (port >= 0x510 && port < 0x5B0) {
    return graphics_.read_port(port);
  }
  switch (port) {
  case 0x21: // the PC-8801's serial line: ready to send
    return 0x05;
  case 0x30:
  case 0x31:
    return switches()[static_cast<std::size_t>(2 + (port & 1) * 4)];
  case 0x32:
    return misc_control_;
  case 0x40:
    return static_cast<std::uint8_t>(0xC0 | (video_.blanked() ? 0x20 : 0) | (calendar_.output() ? 0x10 : 0) |
                                     (options_.high_scan ? 0 : 0x02));
  case 0x44:
  case 0x45:
  case 0x46:
  case 0x47: {
    const std::uint8_t value = sound_.read(port & 3, now_);
    update_requests();
    schedule();
    return value;
  }
  case 0xFC:
  case 0xFD:
  case 0xFE:
  case 0xFF:
    return disks_.read_unit(port, now_);
  case 0x142:
    return video_.status();
  case 0x14E:
    return video_.read_character();
  case 0x150:
    return static_cast<std::uint8_t>(0xFC | options_.mode);
  case 0x152:
    return static_cast<std::uint8_t>(memory_map_);
  case 0x153:
    return static_cast<std::uint8_t>(memory_map_ >> 8);
  case 0x180:
  case 0x181:
    return 0;
  case 0x184:
  case 0x186:
    return slave_pic_.read(port >> 1 & 1);
  case 0x190:
    return static_cast<std::uint8_t>(0x08 | (started_ ? 1 : 0));
  case 0x1B0:
  case 0x1B2:
  case 0x1B4:
  case 0x1B6:
  case 0x1B8:
  case 0x1BA: {
    const std::uint8_t value = disks_.read(port, now_);
    run_dma();
    update_requests();
    schedule();
    return value;
  }
  case 0x1C1:
    polled_ = true;
    return keyboard_.read_code();
  case 0x1C9:
  case 0x1CB:
  case 0x1CD:
  case 0x1CF:
    return static_cast<std::uint8_t>(system_ppi_.read(port >> 1 & 3));
  default:
    return 0xFF;
  }
}

void Board::out16(int port, std::uint16_t value) {
  // The single plane's patterns and operations are the only registers that take a word otherwise than as two bytes.
  if ((port >= 0x590 && port < 0x594) || (port >= 0x5A0 && port < 0x5A4)) {
    graphics_.write_port_word(port, value);
    return;
  }
  out8(port, static_cast<std::uint8_t>(value));
  out8(port + 1, static_cast<std::uint8_t>(value >> 8));
}

void Board::out8(int port, std::uint8_t value) {
  if (port >= 0xFFF0) {
    catch_up_timer();
    placement_[static_cast<std::size_t>(port & 15)] = value;
    schedule();
    return;
  }
  if (const OnChipPort own = on_chip(port); own.device != OnChip::None) {
    write_on_chip(own, value);
    update_requests();
    schedule();
    return;
  }
  if (Video::has_port(port)) {
    video_.write_port(port, value);
    return;
  }
  if (port >= 0x500 && port < 0x508) {
    sgp_.write(port & 7, value, now_);
    update_requests();
    schedule();
    return;
  }
  if (port >= 0x510 && port < 0x5B0) {
    graphics_.write_port(port, value);
    return;
  }
  switch (port) {
  case 0x10:
    calendar_pins_ = value;
    break;
  case 0x32:
    misc_control_ = value;
    break;
  case 0x40:
    strobes_ = value;
    sound_.set_strobe((value & kMouseStrobe) != 0, now_);
    break;
  case 0x44:
  case 0x45:
  case 0x46:
  case 0x47:
    sound_.write(port & 3, value, now_);
    break;
  case 0xFC:
  case 0xFD:
  case 0xFE:
  case 0xFF:
    disks_.write_unit(port, value, now_);
    break;
  case 0x142:
    video_.command(value);
    break;
  case 0x146:
    video_.parameter(value);
    break;
  case 0x14C:
  case 0x14D:
  case 0x14F:
    video_.select_character(port, value);
    break;
  case 0x152:
    write_memory_map((memory_map_ & 0xFF00) | value);
    break;
  case 0x153:
    write_memory_map((memory_map_ & 0x00FF) | value << 8);
    break;
  case 0x184:
  case 0x186:
    slave_pic_.write(port >> 1 & 1, value);
    break;
  case 0x190:
    started_ = (value & 1) != 0;
    break;
  case 0x197:
    keyboard_.command(value);
    break;
  case 0x198:
    switches_writable_ = false;
    break;
  case 0x19A:
    switches_writable_ = true;
    break;
  case 0x1A8:
    interval_control_ = value;
    interval_time_ =
        (value & kIntervalOn) != 0 ? now_ + kTicksPerSecond / (120 >> (interval_control_ & 3)) : INT64_MAX;
    break;
  case 0x1B0:
  case 0x1B2:
  case 0x1B4:
  case 0x1B6:
  case 0x1BA:
    disks_.write(port, value, now_);
    run_dma();
    break;
  case 0x1C9:
  case 0x1CB:
  case 0x1CD:
  case 0x1CF:
    system_ppi_.write(port >> 1 & 3, value);
    break;
  default:
    return;
  }
  if (port == 0x10 || port == 0x40) {
    // The calendar's three command lines and its data are port 10's, its strobe and clock port 40's.
    calendar_.pins(calendar_pins_ & 7, (calendar_pins_ & 8) != 0, (strobes_ & 2) != 0, (strobes_ & 4) != 0);
  }
  update_requests();
  schedule();
}

void Board::sync_state(emu::StateArchive& archive) {
  archive.section("board", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("text", std::span(text_));
    archive.sync_array("user_characters", std::span(user_characters_));
    archive.sync("now", now_);
    archive.sync("next_event", next_event_);
    archive.sync("timer_time", timer_time_);
    archive.sync("timer_event", timer_event_);
    archive.sync("interval_time", interval_time_);
    archive.sync("frame_start", frame_start_);
    archive.sync("field", field_);
    archive.sync("frame_over", frame_over_);
    archive.sync("polled", polled_);
    archive.sync("waits", waits_);
    archive.sync("memory_map", memory_map_);
    archive.sync_array("placement", std::span(placement_));
    archive.sync("misc_control", misc_control_);
    archive.sync("strobes", strobes_);
    archive.sync("calendar_pins", calendar_pins_);
    archive.sync("interval_control", interval_control_);
    archive.sync("started", started_);
    archive.sync("switches_writable", switches_writable_);
    archive.sync("interrupt_level", interrupt_level_);
    graphics_.sync_state(archive);
    video_.sync_state(archive);
    sgp_.sync_state(archive);
    keyboard_.sync_state(archive);
    sound_.sync_state(archive);
    disks_.sync_state(archive);
    master_pic_.sync_state(archive);
    slave_pic_.sync_state(archive);
    dma_.sync_state(archive);
    timer_.sync_state(archive);
    calendar_.sync_state(archive);
    system_ppi_.sync_state(archive);
  });
}

} // namespace vitrine::cores::pc88va
