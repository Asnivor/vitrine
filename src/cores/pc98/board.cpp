// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// copyright-holders: Angelo Salese, Carl
// Derived from: MAME src/mame/nec/pc9801.cpp and Neko Project II kai io/ (the ports, and what is wired to what)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/board.h"

#include <algorithm>
#include <climits>

namespace vitrine::cores::pc98 {
namespace {

// The least and most a host frame lasts: a field, unless the text GDC is set to something no monitor would show.
constexpr std::int64_t kShortestFrame = kTicksPerSecond / 125;
constexpr std::int64_t kLongestFrame = kTicksPerSecond / 20;

// Sixteen times the keyboard's 19,200 baud, which is also the ARTIC timer's rate.
constexpr std::int64_t kSerialTicks = kTicksPerSecond / 307'200;

// Memory.
constexpr std::uint32_t kText = 0xA0000;
constexpr std::uint32_t kGraphics = 0xA8000;
constexpr std::uint32_t kOptionRoms = 0xC0000;
constexpr std::uint32_t kSoundRom = 0xCC000;
constexpr std::uint32_t kFourthPlane = 0xE0000;
constexpr std::uint32_t kBios = 0xE8000;
constexpr std::uint32_t kItf = 0xF8000;
constexpr std::uint32_t kExtended = 0x100000;
constexpr std::uint32_t kPlaneBytes = 0x8000;
constexpr std::uint32_t kA20 = 0x100000;

// Interrupts: 0 to 7 are the first controller's and the rest the second's.
constexpr int kTimerInterrupt = 0;
constexpr int kKeyboardInterrupt = 1;
constexpr int kVsyncInterrupt = 2;
constexpr int kSerialInterrupt = 4;
constexpr int kSlave = 7;
constexpr int kLowDensityInterrupt = 10 - 8;
constexpr int kHighDensityInterrupt = 11 - 8;
constexpr int kSoundInterrupt = 12 - 8;
constexpr int kMouseInterrupt = 13 - 8;

constexpr int kHighDensityDma = 2;
constexpr int kLowDensityDma = 3;

// Port 35.
constexpr int kBeeperOff = 0x08;
constexpr int kSystemPortsMode = 0x92;
constexpr int kPrinterPortsMode = 0x82;
constexpr int kPpiControl = 3;

// The plane at an address of the graphics memory, blue, red, green and intensity; and where in it.
struct PlaneAddress {
  int plane;
  std::uint32_t offset;
};

constexpr PlaneAddress plane_at(std::uint32_t address) {
  if (address >= kFourthPlane) {
    return {3, address - kFourthPlane};
  }
  return {static_cast<int>((address - kGraphics) / kPlaneBytes), (address - kGraphics) % kPlaneBytes};
}

} // namespace

Board::Board(const Options& options, RomSet roms, emu::ControllerDefinition& controller)
    : options_(options), roms_(std::move(roms)), address_mask_(options.machine.address_mask),
      mirror_(options.machine.address_mask == 0xFFFFF ? 0x100000 : (options.machine.address_mask & 0xFFF00000) + kText),
      timer_ticks_(options.machine.family == ClockFamily::k5MHz ? 520 : 640),
      // On is 0. SW1: the high-resolution monitor, no plasma display, the drives inside, the graphics' colours.
      switches1_(static_cast<std::uint8_t>(0x76 | (options.scan == Video::Scan::k15kHz ? 1 : 0) |
                                           (options.eight_colours ? 0x80 : 0))),
      // SW2: BASIC's 80 columns and 25 lines, the memory switches kept, and the graphics GDC's clock.
      switches2_(static_cast<std::uint8_t>(0x63 | (options.gdc_5mhz ? 0 : 0x80))),
      ram_(options.ram_bytes + (options.ram_bytes > 0xA0000 ? 0x60000 : 0)), characters_(roms_.characters, roms_.kanji),
      video_({options.machine.egc, options.gdc_5mhz, options.scan}, characters_),
      keyboard_(controller, options.machine.keyboard_commands),
      mouse_(controller, 0x40 | (options.machine.family == ClockFamily::k8MHz ? 2 : 0),
             0x08 | (options.machine.processor == Processor::V30 ? 4 : 0)),
      sound_(options.sound, roms_.rhythm, controller), disks_(options.machine.three_mode) {
  calendar_.set(options.clock_start);
}

void Board::power_on() {
  std::ranges::fill(ram_, std::uint8_t{0});
  reset();
}

void Board::reset() {
  processor_reset_ = false;
  a20_ = options_.machine.address_mask == 0xFFFFF;
  set_a20(a20_);
  itf_shown_ = !roms_.itf.empty();
  nmi_enabled_ = false;
  beeper_off_ = true;
  dma_pages_.fill(0);
  dma_banks_.fill(0);
  master_pic_.reset();
  slave_pic_.reset();
  dma_.reset();
  for (int channel = 0; channel < 4; ++channel) {
    dma_.set_dreq(channel, true);
  }
  timer_.reset();
  for (int channel = 0; channel < 3; ++channel) {
    timer_.gate(channel, true);
  }
  timer_time_ = now_;
  keyboard_link_.reset();
  keyboard_link_.set_data_set_ready(true);
  serial_.reset();
  system_ppi_.reset();
  system_ppi_.write(kPpiControl, kSystemPortsMode);
  system_ppi_.write(2, 0xF9);
  printer_ppi_.reset();
  printer_ppi_.write(kPpiControl, kPrinterPortsMode);
  characters_.reset();
  video_.reset(now_);
  keyboard_.reset(now_);
  mouse_.reset(now_);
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
  mouse_.update(input, now_);
  sound_.update(input);
  schedule();
}

std::span<const std::int16_t> Board::end_frame() {
  calendar_.advance(now_ - frame_start_, kTicksPerSecond);
  const auto samples = sound_.end_frame(now_);
  schedule();
  return samples;
}

bool Board::take_polled() {
  // The keyboard scans itself and interrupts, so a program that lets it is always listening.
  const bool listening = (master_pic_.mask() & 1 << kKeyboardInterrupt) == 0 &&
                         (keyboard_link_.command() & devices::I8251::kReceiveEnable) != 0;
  const bool looked = mouse_.take_polled() || polled_;
  return sound_.take_polled() || looked || listening;
}

bool Board::take_processor_reset() {
  const bool reset = processor_reset_;
  processor_reset_ = false;
  return reset;
}

void Board::run_events() {
  const std::int64_t target = now_;
  while (next_event_ <= target) {
    now_ = next_event_;
    if (video_.next_event() <= now_) {
      video_.run_to(now_);
      if (video_.take_vsync_interrupt()) {
        master_pic_.set_request(kVsyncInterrupt, true);
      }
    }
    if (timer_event_ <= now_) {
      catch_up_timer();
      update_beeper();
    }
    if (disks_.next_event() <= now_) {
      disks_.run_to(now_);
    }
    if (serial_event_ <= now_) {
      catch_up_serial();
    }
    if (keyboard_.next_event() <= now_) {
      const bool allowed = (keyboard_link_.command() & devices::I8251::kRequestToSend) == 0 &&
                           (keyboard_link_.command() & devices::I8251::kReceiveEnable) != 0;
      if (const int code = keyboard_.send(now_, allowed); code >= 0) {
        keyboard_link_.receive(static_cast<std::uint8_t>(code));
      }
    }
    if (mouse_.run_to(now_)) {
      slave_pic_.set_request(kMouseInterrupt, false);
      slave_pic_.set_request(kMouseInterrupt, true);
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
  int clocks = timer_.clocks_to_change(0);
  if (!beeper_off_) {
    clocks = std::min(clocks, timer_.clocks_to_change(1));
  }
  timer_event_ = clocks == INT_MAX ? INT64_MAX : timer_time_ + clocks * timer_ticks_;
  const std::int64_t serial = std::min(keyboard_link_.next_event(), serial_.next_event());
  serial_event_ = serial == INT64_MAX ? INT64_MAX : serial * kSerialTicks;
  // Once a frame is over its limit no longer counts: the host is about to start the next.
  const std::int64_t limit = frame_over_ ? INT64_MAX : frame_start_ + kLongestFrame;
  next_event_ = std::min({video_.next_event(), timer_event_, disks_.next_event(), serial_event_, keyboard_.next_event(),
                          mouse_.next_event(), sound_.next_event(), limit});
}

void Board::catch_up_timer() {
  const std::int64_t clocks = (now_ - timer_time_) / timer_ticks_;
  if (clocks > 0) {
    timer_time_ += clocks * timer_ticks_;
    for (int channel = 0; channel < 3; ++channel) {
      timer_.clock(channel, static_cast<int>(clocks));
    }
  }
}

void Board::catch_up_serial() {
  const std::int64_t clock = now_ / kSerialTicks;
  keyboard_link_.run_to(clock);
  serial_.run_to(clock);
  if (const int command = keyboard_link_.take_sent(); command >= 0) {
    keyboard_.command(static_cast<std::uint8_t>(command), now_);
  }
  (void)serial_.take_sent(); // nothing is connected
}

void Board::update_beeper() { sound_.set_beeper(!beeper_off_ && timer_.output(1), now_); }

void Board::update_requests() {
  master_pic_.set_request(kTimerInterrupt, timer_.output(0));
  master_pic_.set_request(kKeyboardInterrupt, keyboard_link_.receive_ready());
  // Port 35's low bits let the serial chip's three conditions through.
  const int serial = (serial_.receive_ready() ? 1 : 0) | (serial_.transmit_empty() ? 2 : 0) |
                     (serial_.transmit_ready() ? 4 : 0);
  master_pic_.set_request(kSerialInterrupt, (serial & system_ppi_.read(2) & 7) != 0);

  const bool high_density = disks_.high_density_ports();
  slave_pic_.set_request(kHighDensityInterrupt, high_density && disks_.interrupt());
  slave_pic_.set_request(kLowDensityInterrupt, !high_density && disks_.interrupt());
  if (sound_.take_request()) {
    slave_pic_.set_request(kSoundInterrupt, false);
  }
  slave_pic_.set_request(kSoundInterrupt, sound_.interrupt());

  update_dma_requests();
  update_interrupt();
}

void Board::update_dma_requests() {
  // The request lines are active when low, and the BIOS tells the controller so.
  const bool high_density = disks_.high_density_ports();
  dma_.set_dreq(kHighDensityDma, !(high_density && disks_.data_request()));
  dma_.set_dreq(kLowDensityDma, !(!high_density && disks_.data_request()));
}

void Board::update_interrupt() {
  master_pic_.set_request(kSlave, slave_pic_.interrupt());
  const bool level = master_pic_.interrupt();
  if (level != interrupt_level_) {
    interrupt_level_ = level;
    if (processor_ != nullptr) {
      processor_->set_interrupt(level);
    }
  }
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

void Board::set_a20(bool on) {
  a20_ = on;
  const std::uint32_t mask = options_.machine.address_mask;
  address_mask_ = on ? mask : mask & ~kA20;
  // With line 20 held low the top of the memory is at an address one megabyte down.
  if (mask != 0xFFFFF) {
    mirror_ = (address_mask_ & 0xFFF00000) + kText;
  }
  if (processor_ != nullptr) {
    processor_->flush_pages();
  }
}

const std::uint8_t* Board::rom_at(std::uint32_t address) const {
  if (address >= kItf && itf_shown_) {
    return &roms_.itf[address - kItf];
  }
  if (address >= kBios) {
    return &roms_.bios[address - kBios];
  }
  if (address >= kSoundRom && address - kSoundRom < roms_.sound.size()) {
    return &roms_.sound[address - kSoundRom];
  }
  return nullptr;
}

const std::uint8_t* Board::read_page(std::uint32_t address) const {
  address = decode(address);
  if (address < kText) {
    return &ram_[address];
  }
  if (address >= kExtended) {
    return address < ram_.size() ? &ram_[address] : nullptr;
  }
  return rom_at(address);
}

std::uint8_t* Board::write_page(std::uint32_t address) {
  address = decode(address);
  const bool ram = address < kText || (address >= kExtended && address < ram_.size());
  return ram ? &ram_[address] : nullptr;
}

std::uint8_t Board::read_high8(std::uint32_t address) {
  if (address >= kExtended) {
    return address < ram_.size() ? ram_[address] : 0xFF;
  }
  if (address < kGraphics) {
    return address < kText + 0x5000 ? video_.read_text(address - kText) : 0xFF;
  }
  if (address < kOptionRoms || (address >= kFourthPlane && address < kBios)) {
    const PlaneAddress at = plane_at(address);
    if (at.plane == 3 && !video_.sixteen_colours()) {
      return 0xFF;
    }
    video_.catch_up_drawing(now_);
    return video_.graphics().read8(at.plane, at.offset);
  }
  const std::uint8_t* rom = rom_at(address);
  return rom != nullptr ? *rom : 0xFF;
}

std::uint16_t Board::read_high16(std::uint32_t address) {
  const std::uint32_t target = decode(address);
  const bool graphics =
      (target >= kGraphics && target < kOptionRoms) || (target >= kFourthPlane && target < kBios);
  if (graphics && (target & 1) == 0) {
    const PlaneAddress at = plane_at(target);
    if (at.plane == 3 && !video_.sixteen_colours()) {
      return 0xFFFF;
    }
    video_.catch_up_drawing(now_);
    return video_.graphics().read16(at.plane, at.offset);
  }
  const int low = read8(address);
  return static_cast<std::uint16_t>(low | read8(address + 1) << 8);
}

void Board::write_high8(std::uint32_t address, std::uint8_t value) {
  if (address >= kExtended) {
    if (address < ram_.size()) {
      ram_[address] = value;
    }
    return;
  }
  if (address < kGraphics) {
    if (address < kText + 0x5000) {
      video_.write_text(address - kText, value);
    }
    return;
  }
  if (address < kOptionRoms || (address >= kFourthPlane && address < kBios)) {
    const PlaneAddress at = plane_at(address);
    if (at.plane == 3 && !video_.sixteen_colours()) {
      return;
    }
    video_.catch_up_drawing(now_);
    video_.graphics().write8(at.plane, at.offset, value);
  }
}

void Board::write_high16(std::uint32_t address, std::uint16_t value) {
  const std::uint32_t target = decode(address);
  const bool graphics =
      (target >= kGraphics && target < kOptionRoms) || (target >= kFourthPlane && target < kBios);
  if (graphics && (target & 1) == 0) {
    const PlaneAddress at = plane_at(target);
    if (at.plane == 3 && !video_.sixteen_colours()) {
      return;
    }
    video_.catch_up_drawing(now_);
    video_.graphics().write16(at.plane, at.offset, value);
    return;
  }
  write8(address, static_cast<std::uint8_t>(value));
  write8(address + 1, static_cast<std::uint8_t>(value >> 8));
}

std::int64_t Board::memory_wait(std::uint32_t address) const {
  address = decode(address);
  if (address < kText || address >= kExtended) {
    return 0;
  }
  if (address < kGraphics) {
    return kMicrosecond / 10;
  }
  if (address < kOptionRoms || (address >= kFourthPlane && address < kBios)) {
    // Neko Project II's figures: about six 10 MHz clocks while the picture is drawn, eight through the GRCG, and one
    // otherwise.
    if (!video_.displaying()) {
      return kMicrosecond / 10;
    }
    return kMicrosecond * (video_.graphics().grcg_enabled() ? 8 : 6) / 10;
  }
  return 0;
}

std::int64_t Board::port_wait(int) const {
  // One wait state of the first machines; the later ones' ports keep to the expansion bus's pace.
  return options_.machine.processor == Processor::V30 || options_.machine.processor == Processor::I80286
             ? options_.machine.cpu_ticks
             : kMicrosecond * 4 / 10;
}

std::uint8_t Board::peek(std::uint32_t address) const {
  address = decode(address);
  if (address < kText || address >= kExtended) {
    return address < ram_.size() ? ram_[address] : 0xFF;
  }
  if (address < kGraphics) {
    return address < kText + 0x5000 ? video_.read_text(address - kText) : 0xFF;
  }
  if (address < kOptionRoms || (address >= kFourthPlane && address < kBios)) {
    const PlaneAddress at = plane_at(address);
    return video_.graphics().plane_data(0, at.plane)[at.offset];
  }
  const std::uint8_t* rom = rom_at(address);
  return rom != nullptr ? *rom : 0xFF;
}

void Board::poke(std::uint32_t address, std::uint8_t value) {
  if (std::uint8_t* ram = write_page(address)) {
    *ram = value;
  }
}

// ---- ports ----

void Board::SystemPorts::ppi_port_c_output(int latch, bool lower_out, bool) {
  board.catch_up_timer();
  board.beeper_off_ = !lower_out || (latch & kBeeperOff) != 0;
  board.update_beeper();
}

int Board::system_port_b() const {
  // The RS-232C lines are idle; bit 3 is the monitor's kind and bit 0 the calendar's data.
  return 0xE0 | ((switches1_ & 1) == 0 ? 0x08 : 0) | (calendar_.output() ? 1 : 0);
}

int Board::printer_port_b() const {
  const Machine& machine = options_.machine;
  return 0x84 | (machine.family == ClockFamily::k8MHz ? 0x20 : 0) | ((switches1_ & 0x04) != 0 ? 0x10 : 0) |
         ((switches1_ & 0x80) != 0 ? 0x08 : 0) | (machine.processor == Processor::V30 ? 0x02 : 0);
}

void Board::write_dma_page(int port, std::uint8_t value) {
  if (port == 0x29) {
    dma_banks_[value & 3] = value >> 2 & 3;
    return;
  }
  static constexpr std::array<std::size_t, 4> kChannels{1, 2, 3, 0};
  dma_pages_[kChannels[static_cast<std::size_t>(port >> 1 & 3)]] = value;
}

std::uint8_t Board::in8(int port) {
  std::uint8_t value = 0xFF;
  if (sound_.read(port, value, now_)) {
    update_requests();
    schedule();
    return value;
  }
  if ((port & 0xFFF8) == 0x90 || (port & 0xFFF8) == 0xC8 || port == 0xBE || port == 0x4BE) {
    if ((port & 1) == 0 && disks_.read(port, value, now_)) {
      update_requests();
      schedule();
    }
    return value;
  }
  if (port >= 0x3FD9 && port <= 0x3FDF && options_.machine.processor != Processor::V30) {
    port = 0x71 + (port - 0x3FD9);
  }
  if (port < 0x20) {
    if ((port & 1) != 0) {
      return dma_.read(port >> 1);
    }
    devices::I8259& pic = (port & 8) != 0 ? slave_pic_ : master_pic_;
    value = pic.read(port >> 1 & 1);
    update_interrupt();
    return value;
  }
  if (port >= 0xA0 && port < 0xB0) {
    return video_.read_port(port, now_);
  }
  if (port >= 0x60 && port < 0x80) {
    if ((port & 1) == 0) {
      return video_.read_port(port, now_);
    }
    if (port >= 0x71 && port <= 0x77) {
      catch_up_timer();
      return timer_.read(port >> 1 & 3);
    }
    return 0xFF;
  }
  switch (port) {
  case 0x30:
  case 0x32:
    catch_up_serial();
    value = port == 0x30 ? serial_.read_data() : serial_.status();
    update_requests();
    return value;
  case 0x31:
  case 0x33:
  case 0x35:
  case 0x37: return static_cast<std::uint8_t>(system_ppi_.read(port >> 1 & 3));
  case 0x40:
  case 0x42:
  case 0x44:
  case 0x46: return static_cast<std::uint8_t>(printer_ppi_.read(port >> 1 & 3));
  case 0x41:
    polled_ = true;
    value = keyboard_link_.read_data();
    update_requests();
    return value;
  case 0x43:
    polled_ = true;
    catch_up_serial();
    return keyboard_link_.status();
  case 0x5C:
  case 0x5D:
  case 0x5E:
  case 0x5F: {
    if (options_.machine.processor == Processor::V30 || options_.machine.processor == Processor::I80286) {
      return 0xFF;
    }
    const std::int64_t count = now_ / kSerialTicks;
    return static_cast<std::uint8_t>(port == 0x5C ? count : port == 0x5F ? count >> 16 : count >> 8);
  }
  case 0xF0: return 0;
  case 0xF2: return static_cast<std::uint8_t>(a20_ ? 0xFE : 0xFF);
  case 0xF6: return static_cast<std::uint8_t>(0xFC | (nmi_enabled_ ? 2 : 0) | (a20_ ? 0 : 1));
  case 0x7FD9:
  case 0x7FDB:
  case 0x7FDD:
  case 0x7FDF: return mouse_.read((port - 0x7FD9) >> 1, now_);
  default: return 0xFF;
  }
}

std::uint16_t Board::in16(int port) {
  if (port == 0x5E) {
    return static_cast<std::uint16_t>(in8(0x5E) | in8(0x5F) << 8);
  }
  const int low = in8(port);
  return static_cast<std::uint16_t>(low | in8((port + 1) & 0xFFFF) << 8);
}

void Board::out8(int port, std::uint8_t value) {
  if (sound_.write(port, value, now_)) {
    update_requests();
    schedule();
    return;
  }
  if ((port & 0xFFF8) == 0x90 || (port & 0xFFF8) == 0xC8 || port == 0xBE || port == 0x4BE) {
    if ((port & 1) == 0 && disks_.write(port, value, now_)) {
      update_requests();
      schedule();
    }
    return;
  }
  if (port >= 0x3FD9 && port <= 0x3FDF && options_.machine.processor != Processor::V30) {
    port = 0x71 + (port - 0x3FD9);
  }
  if (port < 0x20) {
    if ((port & 1) != 0) {
      dma_.write(port >> 1, value);
    } else {
      devices::I8259& pic = (port & 8) != 0 ? slave_pic_ : master_pic_;
      pic.write(port >> 1 & 1, value);
      update_interrupt();
    }
    return;
  }
  if (port >= 0xA0 && port < 0xB0) {
    video_.write_port(port, value, now_);
    schedule();
    return;
  }
  if (port >= 0x4A0 && port < 0x4B0) {
    video_.graphics().write_egc8(port, value);
    return;
  }
  if (port >= 0x60 && port < 0x80) {
    if ((port & 1) == 0) {
      if (port == 0x64) {
        master_pic_.set_request(kVsyncInterrupt, false);
        update_interrupt();
      }
      video_.write_port(port, value, now_);
    } else if (port >= 0x71 && port <= 0x77) {
      catch_up_timer();
      timer_.write(port >> 1 & 3, value);
      update_beeper();
      update_requests();
    }
    schedule();
    return;
  }
  switch (port) {
  case 0x20:
    calendar_.pins(value & 7, (value & 0x20) != 0, (value & 0x08) != 0, (value & 0x10) != 0);
    break;
  case 0x21:
  case 0x23:
  case 0x25:
  case 0x27:
  case 0x29: write_dma_page(port, value); break;
  case 0x30:
  case 0x32:
    catch_up_serial();
    if (port == 0x30) {
      serial_.write_data(value);
    } else {
      serial_.write_control(value);
    }
    update_requests();
    schedule();
    break;
  case 0x31:
  case 0x33:
  case 0x35:
  case 0x37:
    system_ppi_.write(port >> 1 & 3, value);
    update_requests();
    schedule();
    break;
  case 0x40:
  case 0x42:
  case 0x44:
  case 0x46: printer_ppi_.write(port >> 1 & 3, value); break;
  case 0x41:
    catch_up_serial();
    keyboard_link_.write_data(value);
    schedule();
    break;
  case 0x43: {
    catch_up_serial();
    const int before = keyboard_link_.command();
    keyboard_link_.write_control(value);
    // The end of a break resets the keyboard.
    if ((before & ~keyboard_link_.command() & devices::I8251::kSendBreak) != 0) {
      keyboard_.reset(now_);
    }
    update_requests();
    schedule();
    break;
  }
  case 0x50: nmi_enabled_ = false; break;
  case 0x52: nmi_enabled_ = true; break;
  case 0x5F: processor_->stall(kMicrosecond * 6 / 10); break;
  case 0xF0:
    processor_reset_ = true;
    if (options_.machine.address_mask != 0xFFFFF) {
      set_a20(false);
    }
    break;
  case 0xF2: set_a20(true); break;
  case 0xF6:
    if ((value & 0xFE) == 2 && options_.machine.address_mask != 0xFFFFF) {
      set_a20((value & 1) == 0);
    }
    break;
  case 0x43D:
    if (!roms_.itf.empty() && (value == 0x10 || value == 0x12 || value == 0x00 || value == 0x18)) {
      itf_shown_ = value == 0x10 || value == 0x00;
      processor_->flush_pages();
    }
    break;
  case 0x7FD9:
  case 0x7FDB:
  case 0x7FDD:
  case 0x7FDF:
    mouse_.write((port - 0x7FD9) >> 1, value, now_);
    schedule();
    break;
  case 0xBFDB: mouse_.set_rate(value); break;
  default: break;
  }
}

void Board::out16(int port, std::uint16_t value) {
  if (port >= 0x4A0 && port < 0x4B0 && (port & 1) == 0) {
    video_.graphics().write_egc16(port, value);
    return;
  }
  out8(port, static_cast<std::uint8_t>(value));
  out8((port + 1) & 0xFFFF, static_cast<std::uint8_t>(value >> 8));
}

// ---- DMA ----

std::uint32_t Board::dma_address(int channel, std::uint16_t address) {
  const auto index = static_cast<std::size_t>(channel);
  const std::uint32_t result = dma_pages_[index] << 16 | address;
  if (address == 0xFFFF && dma_banks_[index] != 0) {
    // Within the megabyte, or beyond it.
    const std::uint32_t carry = dma_banks_[index] == 1 ? 0x0F : 0xFF;
    dma_pages_[index] = (dma_pages_[index] & ~carry) | ((dma_pages_[index] + 1) & carry);
  }
  return result;
}

void Board::clock_dma() {
  dma_.clock(*this);
  update_dma_requests();
}

std::uint8_t Board::dma_device_read(int channel) {
  return channel == kHighDensityDma || channel == kLowDensityDma ? disks_.dma_read() : std::uint8_t{0xFF};
}

void Board::dma_device_write(int channel, std::uint8_t value) {
  if (channel == kHighDensityDma || channel == kLowDensityDma) {
    disks_.dma_write(value);
  }
}

void Board::dma_end(int channel) {
  if (channel == kHighDensityDma || channel == kLowDensityDma) {
    disks_.terminal_count();
  }
}

void Board::sync_state(emu::StateArchive& archive) {
  archive.section("board", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("now", now_);
    archive.sync("timer_time", timer_time_);
    archive.sync("frame_start", frame_start_);
    archive.sync("field", field_);
    archive.sync("processor_reset", processor_reset_);
    archive.sync("a20", a20_);
    archive.sync("itf_shown", itf_shown_);
    archive.sync("nmi_enabled", nmi_enabled_);
    archive.sync("interrupt_level", interrupt_level_);
    archive.sync("beeper_off", beeper_off_);
    archive.sync_array("dma_pages", std::span(dma_pages_));
    archive.sync_array("dma_banks", std::span(dma_banks_));
    characters_.sync_state(archive);
    video_.sync_state(archive);
    keyboard_.sync_state(archive);
    mouse_.sync_state(archive);
    sound_.sync_state(archive);
    disks_.sync_state(archive);
    master_pic_.sync_state(archive);
    slave_pic_.sync_state(archive);
    dma_.sync_state(archive);
    timer_.sync_state(archive);
    keyboard_link_.sync_state(archive);
    serial_.sync_state(archive);
    calendar_.sync_state(archive);
    system_ppi_.sync_state(archive);
    printer_ppi_.sync_state(archive);
  });
  if (archive.is_reading()) {
    set_a20(a20_);
    schedule();
  }
}

} // namespace vitrine::cores::pc98
