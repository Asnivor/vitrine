// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// copyright-holders: Angelo Salese, Carl
// Derived from: MAME @ db241df3f0
//               src/mame/nec/pc9801.cpp and Neko Project II kai io/ (the ports, and what is wired to what)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/board.h"

#include <algorithm>
#include <bit>
#include <climits>

#include "common/least.h"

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
constexpr std::uint32_t kIdeRam = 0xDA000;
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
constexpr int kMidiInterrupt = 6;
constexpr int kSlave = 7;
constexpr int kCoprocessorInterrupt = 8 - 8;
constexpr int kLowDensityInterrupt = 10 - 8;
constexpr int kHighDensityInterrupt = 11 - 8;
constexpr int kSoundInterrupt = 12 - 8;
constexpr int kMouseInterrupt = 13 - 8;
constexpr int kHardDiskInterrupt = 9 - 8;

constexpr int kSasiDma = 0;
constexpr int kHighDensityDma = 2;
constexpr int kLowDensityDma = 3;

// The MPU-PC98 as it is delivered: these ports, and INT2.
constexpr int kMidiData = 0xE0D0;
constexpr int kMidiControl = 0xE0D2;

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
      video_({options.machine.egc, options.gdc_5mhz, options.scan, options.machine.pegc}, characters_),
      keyboard_(controller, options.machine.keyboard_commands),
      mouse_(controller, 0x40 | (options.machine.family == ClockFamily::k8MHz ? 2 : 0),
             0x08 | (options.machine.processor == Processor::V30 ? 4 : 0)),
      sound_(options.sound, roms_.rhythm, controller),
      disks_({options.machine.three_mode, options.machine.three_half_inch, options.machine.hard_disks,
              options.machine.cd}) {
  calendar_.set(options.clock_start);
  set_default_soft_switches();
  if (options.machine.soft_switches || options.machine.pegc) {
    window_.resize(kWindowBytes);
  }
  if (options.machine.cd) {
    sound_.connect_cd(disks_.ide()->cable(1).cd(0));
  }
}

void Board::power_on() {
  std::ranges::fill(ram_, std::uint8_t{0});
  std::ranges::fill(window_, std::uint8_t{0});
  reset();
}

void Board::reset() {
  processor_reset_ = false;
  a20_ = options_.machine.address_mask == 0xFFFFF;
  set_a20(a20_);
  itf_shown_ = !roms_.itf.empty();
  overlay_ = -1;
  window_shown_ = false;
  soft_switch_bank_ = 0;
  hidden_switch_row_ = 0;
  hidden_switch_column_ = 0;
  dma_access_ = 0;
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
  midi_.reset(now_);
  system_ppi_.reset();
  system_ppi_.write(kPpiControl, kSystemPortsMode);
  system_ppi_.write(2, 0xF9);
  printer_ppi_.reset();
  printer_ppi_.write(kPpiControl, kPrinterPortsMode);
  characters_.reset();
  fill_battery_memory();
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

void Board::reset_processor() {
  processor_reset_ = true;
  if (options_.machine.address_mask != 0xFFFFF) {
    set_a20(false);
  }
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
    if (midi_.next_event() <= now_) {
      midi_.run_to(now_);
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
  next_event_ = least(video_.next_event(), timer_event_, disks_.next_event(), serial_event_, keyboard_.next_event(),
                      mouse_.next_event(), sound_.next_event(), midi_.next_event(), limit);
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

void Board::run_cd_audio() {
  if (options_.machine.cd && disks_.ide()->cable(1).cd(0).playing()) {
    sound_.run_to(now_);
  }
}

void Board::update_beeper() { sound_.set_beeper(!beeper_off_ && timer_.output(1), now_); }

void Board::update_requests() {
  master_pic_.set_request(kTimerInterrupt, timer_.output(0));
  master_pic_.set_request(kKeyboardInterrupt, keyboard_link_.receive_ready());
  // Port 35's low bits let the serial chip's three conditions through.
  const int serial =
      (serial_.receive_ready() ? 1 : 0) | (serial_.transmit_empty() ? 2 : 0) | (serial_.transmit_ready() ? 4 : 0);
  master_pic_.set_request(kSerialInterrupt, (serial & system_ppi_.read(2) & 7) != 0);

  master_pic_.set_request(kMidiInterrupt, midi_.interrupt());

  const bool high_density = disks_.high_density_ports();
  slave_pic_.set_request(kHighDensityInterrupt, high_density && disks_.interrupt());
  slave_pic_.set_request(kLowDensityInterrupt, !high_density && disks_.interrupt());
  slave_pic_.set_request(kHardDiskInterrupt, disks_.hard_disk_interrupt());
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
  dma_.set_dreq(kSasiDma, disks_.sasi() == nullptr || !disks_.sasi()->data_request());
  dma_.set_dreq(kLowDensityDma, !(!high_density && disks_.data_request()));
}

void Board::coprocessor_error() {
  slave_pic_.set_request(kCoprocessorInterrupt, false);
  slave_pic_.set_request(kCoprocessorInterrupt, true);
  update_interrupt();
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
    processor_->refresh_pages();
  }
}

const std::uint8_t* Board::rom_at(std::uint32_t address) const {
  if (address >= kItf && overlay_ >= 0) {
    return &roms_.overlays[static_cast<std::size_t>(overlay_)][address - kItf];
  }
  if (address >= kItf && itf_shown_) {
    return &roms_.itf[address - kItf];
  }
  if (address >= kBios) {
    return &roms_.bios[address - kBios];
  }
  if (address >= kSoundRom && address - kSoundRom < roms_.sound.size()) {
    return &roms_.sound[address - kSoundRom];
  }
  if (address >= roms_.disk_at && address - roms_.disk_at < roms_.disk.size()) {
    return &roms_.disk[address - roms_.disk_at];
  }
  if (const Ide* ide = disks_.ide(); ide != nullptr && address >= kIdeRam && address < kIdeRam + Ide::kRamBytes) {
    return ide->ram_connected() ? &ide->ram()[address - kIdeRam] : nullptr;
  }
  return nullptr;
}

const std::uint8_t* Board::read_page(std::uint32_t address) const {
  address = decode(address);
  if (in_window(address)) {
    return &window_[address - kWindow];
  }
  if (address < kText) {
    return &ram_[address];
  }
  if (address >= kExtended) {
    return address < ram_.size() ? &ram_[address] : linear_graphics(address);
  }
  if (address >= kGraphics && address < kOptionRoms && video_.colours_256()) {
    return const_cast<Board*>(this)->write_page(address);
  }
  return rom_at(address);
}

std::uint8_t* Board::write_page(std::uint32_t address) {
  address = decode(address);
  if (in_window(address)) {
    return &window_[address - kWindow];
  }
  if (address < kText || (address >= kExtended && address < ram_.size())) {
    return &ram_[address];
  }
  if (address >= kExtended) {
    return linear_graphics(address);
  }
  if (address >= kGraphics && address < kOptionRoms && video_.colours_256()) {
    return video_.pegc().window(address - kGraphics);
  }
  Ide* ide = disks_.ide();
  if (ide != nullptr && ide->ram_connected() && address >= kIdeRam && address < kIdeRam + Ide::kRamBytes) {
    return &ide->ram()[address - kIdeRam];
  }
  return nullptr;
}

std::uint8_t Board::read_high8(std::uint32_t address) {
  if (in_window(address)) {
    return window_[address - kWindow];
  }
  if (address >= kExtended) {
    const std::uint8_t* graphics = linear_graphics(address);
    return address < ram_.size() ? ram_[address] : graphics != nullptr ? *graphics : 0xFF;
  }
  if (address < kGraphics) {
    return address < kText + 0x5000 ? video_.read_text(address - kText) : 0xFF;
  }
  if (address < kOptionRoms || (address >= kFourthPlane && address < kBios)) {
    if (video_.colours_256()) {
      return static_cast<std::uint8_t>(read_pegc(address, false));
    }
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

std::uint16_t Board::read_pegc(std::uint32_t address, bool word) {
  Pegc& pegc = video_.pegc();
  if (address >= kFourthPlane) {
    const std::uint32_t offset = address - kFourthPlane;
    const int low = pegc.read_register(offset);
    return static_cast<std::uint16_t>(word ? low | pegc.read_register(offset + 1) << 8 : low);
  }
  return word ? pegc.read16(address - kGraphics) : pegc.read8(address - kGraphics);
}

void Board::write_pegc(std::uint32_t address, std::uint16_t value, bool word) {
  Pegc& pegc = video_.pegc();
  if (address >= kFourthPlane) {
    const std::uint32_t offset = address - kFourthPlane;
    bool moved = pegc.write_register(offset, static_cast<std::uint8_t>(value));
    if (word) {
      moved = pegc.write_register(offset + 1, static_cast<std::uint8_t>(value >> 8)) || moved;
    }
    if (moved) {
      processor_->refresh_pages();
    }
  } else if (word) {
    pegc.write16(address - kGraphics, value);
  } else {
    pegc.write8(address - kGraphics, static_cast<std::uint8_t>(value));
  }
}

std::uint16_t Board::read_high16(std::uint32_t address) {
  const std::uint32_t target = decode(address);
  const bool graphics = !in_window(target) &&
                        ((target >= kGraphics && target < kOptionRoms) || (target >= kFourthPlane && target < kBios));
  if (graphics && (target & 1) == 0) {
    if (video_.colours_256()) {
      return read_pegc(target, true);
    }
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
  if (in_window(address)) {
    window_[address - kWindow] = value;
    return;
  }
  if (address >= kExtended) {
    if (std::uint8_t* memory = write_page(address)) {
      *memory = value;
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
    if (video_.colours_256()) {
      write_pegc(address, value, false);
      return;
    }
    const PlaneAddress at = plane_at(address);
    if (at.plane == 3 && !video_.sixteen_colours()) {
      return;
    }
    video_.catch_up_drawing(now_);
    video_.graphics().write8(at.plane, at.offset, value);
  } else if (std::uint8_t* ram = write_page(address)) {
    *ram = value;
  }
}

void Board::write_high16(std::uint32_t address, std::uint16_t value) {
  const std::uint32_t target = decode(address);
  const bool graphics = !in_window(target) &&
                        ((target >= kGraphics && target < kOptionRoms) || (target >= kFourthPlane && target < kBios));
  if (graphics && (target & 1) == 0) {
    if (video_.colours_256()) {
      write_pegc(target, value, true);
      return;
    }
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
  if (in_window(address)) {
    return 0;
  }
  if (address < kText || address >= kExtended) {
    return 0;
  }
  if (address < kGraphics) {
    return kMicrosecond / 10;
  }
  if (address < kOptionRoms || (address >= kFourthPlane && address < kBios)) {
    // Neko Project II's figures: about six 10 MHz clocks while the picture is drawn, eight through the GRCG, and one
    // otherwise.
    if (!video_.displaying() || video_.colours_256()) {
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
  if (in_window(address)) {
    return window_[address - kWindow];
  }
  if (address < kText || address >= kExtended) {
    const std::uint8_t* graphics = linear_graphics(address);
    return address < ram_.size() ? ram_[address] : graphics != nullptr ? *graphics : 0xFF;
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

// The later machines: their hard disks, their switches in battery-backed memory (two banks of twelve bytes, a byte to a
// port, 841E to 8F1E), the ROM's other banks and the line rate.
bool Board::read_late_port(int port, std::uint8_t& value) {
  if (Ide* ide = disks_.ide(); ide != nullptr && Ide::has_port(port)) {
    run_cd_audio();
    value = ide->read(port, now_);
    update_requests();
    schedule();
    return true;
  }
  if (Sasi* sasi = disks_.sasi(); sasi != nullptr && (port == 0x80 || port == 0x82)) {
    value = sasi->read(port, now_);
    update_requests();
    schedule();
    return true;
  }
  if (options_.machine.soft_switches && (port & 0xF0FF) == 0x801E && port >= 0x841E) {
    value = soft_switches_[static_cast<std::size_t>(soft_switch_bank_ * 12 + (port >> 8 & 15) - 4)];
    return true;
  }
  if (port == 0x439) {
    value = dma_access_;
    return true;
  }
  if (options_.machine.pegc && port == 0x9A0) {
    value = video_.asked_mode();
    return true;
  }
  if (options_.machine.hidden_switches && port == 0x468) {
    value = hidden_switches_[hidden_switch_row_ * kSwitchRow + hidden_switch_column_++];
    return true;
  }
  if (options_.machine.scan_31khz && port == 0x9A8) {
    value = video_.selected_31khz() ? 1 : 0;
    return true;
  }
  if (options_.machine.rom_overlay && port >= 0x530 && port <= 0x534) {
    value = 0; // the processor's speed: high
    return true;
  }
  return false;
}

bool Board::write_late_port(int port, std::uint8_t value) {
  if (Ide* ide = disks_.ide(); ide != nullptr && Ide::has_port(port)) {
    run_cd_audio();
    ide->write(port, value, now_);
    if (port == 0x1E8E) {
      processor_->refresh_pages();
    }
    update_requests();
    schedule();
    return true;
  }
  if (Sasi* sasi = disks_.sasi(); sasi != nullptr && (port == 0x80 || port == 0x82)) {
    sasi->write(port, value, now_);
    update_requests();
    schedule();
    return true;
  }
  if (options_.machine.soft_switches) {
    if ((port & 0xF0FF) == 0x801E && port >= 0x841E) {
      soft_switches_[static_cast<std::size_t>(soft_switch_bank_ * 12 + (port >> 8 & 15) - 4)] = value;
      show_battery_memory();
      return true;
    }
    if (port == 0x8F1F && (value == 0x80 || value == 0xC0)) {
      soft_switch_bank_ = value >> 6 & 1;
      return true;
    }
    if (port == 0xF6 && (value == 0xA0 || value == 0xE0)) {
      soft_switch_bank_ = value >> 6 & 1;
      return true;
    }
  }
  if (port == 0x439) {
    dma_access_ = value;
    return true;
  }
  if (options_.machine.pegc && port == 0x9A0) {
    video_.ask_mode(value);
    return true;
  }
  if (options_.machine.hidden_switches && (port == 0x468 || port == 0x46C)) {
    if (port == 0x468) {
      hidden_switches_[hidden_switch_row_ * kSwitchRow + hidden_switch_column_++] = value;
    } else {
      hidden_switch_row_ = value & 0x1F;
      hidden_switch_column_ = 0;
    }
    return true;
  }
  if (options_.machine.scan_31khz && port == 0x9A8) {
    video_.select_31khz((value & 3) == 1);
    return true;
  }
  if (port == 0x43F && (value & 0xF0) == 0x20 && !window_.empty()) {
    window_shown_ = (value & 2) != 0;
    processor_->refresh_pages();
    return true;
  }
  if (options_.machine.rom_overlay && port == 0x43F && (value & 0xF0) == 0xE0) {
    const int overlay = value & 7;
    overlay_ = (value & 8) == 0 && !roms_.overlays[static_cast<std::size_t>(overlay)].empty() ? overlay : -1;
    processor_->refresh_pages();
    return true;
  }
  return false;
}

// The start-up code of the US and the BX2 takes the switches from where the battery keeps them: a character of the
// user's own, 0156, one bank in each half.
void Board::fill_battery_memory() {
  if (!options_.machine.soft_switches) {
    return;
  }
  if (options_.machine.rom_overlay) {
    characters_.show_kept(true);
  }
  constexpr std::uint32_t kKept = 0x01560;
  for (std::uint32_t i = 0; i < 12; ++i) {
    characters_.write(kKept + CharacterGenerator::kRight + i, soft_switches_[i]);
    characters_.write(kKept + i, soft_switches_[12 + i]);
  }
  if (options_.machine.rom_overlay) {
    // The BX2 also keeps what it found the last time that it started, which it would otherwise look for and start
    // again: as its start-up code leaves it.
    struct Kept {
      std::uint32_t glyph;
      std::array<std::uint8_t, 16> bytes;
    };
    static constexpr Kept kLastTime[] = {
        {0x10560, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x04, 0, 0x04, 0x35, 0}},
        {0x12560, {0, 0, 0, 0, 0, 0, 0x01, 0, 0, 0x05, 0, 0xFF, 0xFF, 0, 0, 0}},
        {0x20560, {0, 0xC1, 0x8C, 0x80, 0xCD, 0xFF, 0, 0, 0xAA, 0x55, 0x68, 0x86, 0x82, 0xFF, 0, 0}},
        {0x21560, {0, 0, 0x03, 0, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {0x2A560, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x1F, 0x1F, 0xFF, 0xFF, 0x1F, 0x1F}},
        {0x2B560, {0xFF, 0xFF}},
        {0x30560, {0x20}}};
    for (const Kept& kept : kLastTime) {
      for (std::uint32_t i = 0; i < kept.bytes.size(); ++i) {
        characters_.write(kept.glyph + CharacterGenerator::kRight + i, kept.bytes[i]);
      }
    }
    // What it puts into port 31, upside down; and the byte that brings the ten to nothing.
    const int port_31 = 0xFF ^ soft_switches_[1];
    characters_.write(0x20562 + CharacterGenerator::kRight, static_cast<std::uint8_t>(port_31));
    // Bit 7 of byte 4 leaves ROM BASIC out, as NEC sent the machine out.
    const int basic = options_.rom_basic ? 0x4D : 0xCD;
    characters_.write(0x20564 + CharacterGenerator::kRight, static_cast<std::uint8_t>(basic));
    characters_.write(0x2056A + CharacterGenerator::kRight,
                      static_cast<std::uint8_t>(0x68 + 0x8C - port_31 + 0xCD - basic));
    show_battery_memory();
  }
}

// Bit 2 of switch 8E1E puts the BX2's battery-backed memory where the user's characters are. Its start-up code sets it
// to look at what it keeps, and clears it to test the characters and before it hands over to the BIOS.
void Board::show_battery_memory() {
  constexpr std::size_t kSwitch8E = 10;
  if (options_.machine.rom_overlay) {
    characters_.show_kept((soft_switches_[kSwitch8E] & 0x04) != 0);
  }
}

// The machines' own defaults, from their start-up code, which would otherwise write them, say so and start again. Each
// byte's parity is odd. The second is port 31's DIP switch, with bit 4 for the parity.
void Board::set_default_soft_switches() {
  soft_switches_ = {0x7F, 0xE3, 0x7F, 0x3E, 0xDC, 0x70, 0x39, 0x7C, 0x7F, 0x0B, 0xD0, 0xFE,
                    0x7F, 0x7F, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0xFE, 0x00};
  if (options_.machine.rom_overlay) {
    soft_switches_ = {0x7C, 0x73, 0xF7, 0x3E, 0xDC, 0xF0, 0x79, 0x7C, 0x7F, 0x0B, 0x68, 0x98,
                      0x8F, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80};
  }
  constexpr int kParity = 0x10;
  const int switches = switches2_ & ~kParity;
  soft_switches_[1] = static_cast<std::uint8_t>(
      (std::popcount(static_cast<unsigned>(switches)) & 1) != 0 ? switches : switches | kParity);
  if (options_.machine.hidden_switches) {
    // What the PC-9821As's start-up code writes when it finds none, before it asks for them to be set. The second is
    // what it puts into port 31, upside down; bit 7 of the fourth leaves ROM BASIC out; and the tenth brings the ten to
    // nothing.
    const int port_31 = 0xFF ^ soft_switches_[1];
    const int basic = options_.rom_basic ? 0x04 : 0x84;
    const int sum = 0xC1 + port_31 + 0x80 + basic + 0xAA + 0x55;
    const std::array<int, 12> set{0xC1, port_31, 0x80, basic, 0, 0, 0, 0xAA, 0x55, -sum, 0x86, 0x82};
    std::ranges::transform(set, hidden_switches_.begin() + 2 * kSwitchRow + 1,
                           [](int value) { return static_cast<std::uint8_t>(value); });
    hidden_switches_[3 * kSwitchRow] = 0x20;
  }
}

std::uint8_t Board::in8(int port) {
  std::uint8_t value = 0xFF;
  if (read_late_port(port, value)) {
    return value;
  }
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
  case 0x37:
    return static_cast<std::uint8_t>(system_ppi_.read(port >> 1 & 3));
  case 0x40:
  case 0x42:
  case 0x44:
  case 0x46:
    return static_cast<std::uint8_t>(printer_ppi_.read(port >> 1 & 3));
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
  // The BX2 waits for bit 0 after each write to its extended memory.
  case 0xF0:
    return options_.machine.rom_overlay ? 1 : 0;
  case kMidiData:
  case kMidiControl:
    if (!options_.midi) {
      return 0xFF;
    }
    midi_.run_to(now_);
    value = port == kMidiData ? midi_.read_data() : midi_.status();
    update_requests();
    return value;
  case 0xF2:
    return static_cast<std::uint8_t>(a20_ ? 0xFE : 0xFF);
  case 0xF6:
    return static_cast<std::uint8_t>(0xFC | (nmi_enabled_ ? 2 : 0) | (a20_ ? 0 : 1));
  case 0x7FD9:
  case 0x7FDB:
  case 0x7FDD:
  case 0x7FDF:
    return mouse_.read((port - 0x7FD9) >> 1, now_);
  default:
    return 0xFF;
  }
}

std::uint16_t Board::in16(int port) {
  if (Ide* ide = disks_.ide(); ide != nullptr && port == 0x640) {
    const std::uint16_t value = ide->read_data(now_);
    schedule();
    return value;
  }
  if (port == 0x5E) {
    return static_cast<std::uint16_t>(in8(0x5E) | in8(0x5F) << 8);
  }
  const int low = in8(port);
  return static_cast<std::uint16_t>(low | in8((port + 1) & 0xFFFF) << 8);
}

void Board::out8(int port, std::uint8_t value) {
  if (write_late_port(port, value)) {
    return;
  }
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
      const bool colours_256 = video_.colours_256();
      video_.write_port(port, value, now_);
      if (video_.colours_256() != colours_256) {
        processor_->refresh_pages();
      }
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
  case 0x29:
    write_dma_page(port, value);
    break;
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
  case 0x46:
    printer_ppi_.write(port >> 1 & 3, value);
    break;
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
  case 0x50:
    nmi_enabled_ = false;
    break;
  case 0x52:
    nmi_enabled_ = true;
    break;
  case 0x5F:
    processor_->stall(kMicrosecond * 6 / 10);
    break;
  case 0xF0:
    reset_processor();
    break;
  case 0xF2:
    set_a20(true);
    break;
  case 0xF6:
    if ((value & 0xFE) == 2 && options_.machine.address_mask != 0xFFFFF) {
      set_a20((value & 1) == 0);
    }
    break;
  case 0x43D:
    if (!roms_.itf.empty() && (value == 0x10 || value == 0x12 || value == 0x00 || value == 0x02 || value == 0x18)) {
      itf_shown_ = value == 0x10 || value == 0x00;
      overlay_ = -1;
      processor_->refresh_pages();
    }
    break;
  case 0x7FD9:
  case 0x7FDB:
  case 0x7FDD:
  case 0x7FDF:
    mouse_.write((port - 0x7FD9) >> 1, value, now_);
    schedule();
    break;
  case kMidiData:
  case kMidiControl:
    if (options_.midi) {
      if (port == kMidiData) {
        midi_.write_data(value, now_);
      } else {
        midi_.write_command(value, now_);
      }
      update_requests();
      schedule();
    }
    break;
  case 0xBFDB:
    mouse_.set_rate(value);
    break;
  default:
    break;
  }
}

void Board::out16(int port, std::uint16_t value) {
  if (Ide* ide = disks_.ide(); ide != nullptr && port == 0x640) {
    run_cd_audio();
    ide->write_data(value, now_);
    schedule();
    return;
  }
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
  if (channel == kSasiDma && disks_.sasi() != nullptr) {
    return disks_.sasi()->dma_read(now_);
  }
  return channel == kHighDensityDma || channel == kLowDensityDma ? disks_.dma_read() : std::uint8_t{0xFF};
}

void Board::dma_device_write(int channel, std::uint8_t value) {
  if (channel == kHighDensityDma || channel == kLowDensityDma) {
    disks_.dma_write(value);
  } else if (channel == kSasiDma && disks_.sasi() != nullptr) {
    disks_.sasi()->dma_write(value, now_);
  }
}

void Board::dma_device_verify(int channel) {
  // The FS's BIOS verifies a hard disk's sectors this way: DACK alone takes the SASI controller's bytes.
  if (channel == kSasiDma && disks_.sasi() != nullptr) {
    static_cast<void>(disks_.sasi()->dma_read(now_));
  }
}

void Board::dma_end(int channel) {
  if (channel == kHighDensityDma || channel == kLowDensityDma) {
    disks_.terminal_count();
  } else if (channel == kSasiDma && disks_.sasi() != nullptr) {
    disks_.sasi()->terminal_count(now_);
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
    archive.sync("overlay", overlay_);
    archive.sync("window_shown", window_shown_);
    archive.sync_vector("window", window_);
    archive.sync_array("soft_switches", std::span(soft_switches_));
    archive.sync("soft_switch_bank", soft_switch_bank_);
    if (options_.machine.hidden_switches) {
      archive.sync_array("hidden_switches", std::span(hidden_switches_));
      archive.sync("hidden_switch_row", hidden_switch_row_);
      archive.sync("hidden_switch_column", hidden_switch_column_);
    }
    archive.sync("dma_access", dma_access_);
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
    midi_.sync_state(archive);
    system_ppi_.sync_state(archive);
    printer_ppi_.sync_state(archive);
  });
  if (archive.is_reading()) {
    set_a20(a20_);
    schedule();
  }
}

} // namespace vitrine::cores::pc98
