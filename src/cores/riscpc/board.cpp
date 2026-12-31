// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/riscpc/board.h"

#include <algorithm>
#include <bit>

#include "common/least.h"

namespace vitrine::cores::riscpc {
namespace {

constexpr std::uint32_t kPhysical = 0x1FFFFFFF;
constexpr std::size_t kMegabyte = std::size_t{1} << 20;

// What an access costs the processor. A DRAM access takes five 32 MHz clocks, and two for each word after the first
// on the page (Functional Specification 3.6); video RAM is the same.
constexpr std::int32_t kDramFirst = 5 * 30;
constexpr std::int32_t kDramNext = 2 * 30;
constexpr std::int32_t kControllerTime = 240;
constexpr std::int32_t kVideoTime = 90;
constexpr std::int32_t kCombinedTime = 300;
constexpr std::int32_t kOldClock = kTicksPerSecond / 8'000'000;
constexpr std::int64_t kQuadTime = kDramFirst + 3 * kDramNext;
constexpr std::int64_t kCmosClock = kTicksPerSecond / 8'000'000;

// The I/O space (Risc PC Technical Reference Manual, table 1.14).
constexpr std::uint32_t kPeripheral = 0xFFE70000; // without the bits that choose the speed
constexpr std::uint32_t kIomdSpace = 0x03200000;
constexpr std::uint32_t kButtonSpace = 0x03210000;
constexpr std::uint32_t kCombinedStart = 0x03010000;
constexpr std::uint32_t kFloppyDma = 0x03012000;
constexpr std::uint32_t kCombinedEnd = 0x0302B000;
constexpr std::uint32_t kVideoSpace = 0x03400000;
constexpr std::uint32_t kVideoEnd = 0x03800000;
constexpr std::uint32_t kRomControlFirst = 0x80;
constexpr std::uint32_t kRomControlLast = 0x84;
constexpr std::uint32_t kRefresh = 0x8C;
constexpr std::uint32_t kPortRegister = 0x00;
constexpr std::uint32_t kRequestA = 0x14;

constexpr int kIdePort = 0x1F0;
constexpr int kIdeControl = 0x3F6;

constexpr Model kModels[] = {
    {"rpc600", "Risc PC 600", "ARM610", devices::kArm610, 30, Iomd::Kind::kIomd, "350", 8, 1, "350"},
    {"rpc700", "Risc PC 700", "ARM710", devices::kArm710, 40, Iomd::Kind::kIomd, "360", 8, 1, "360"},
    {"a7000", "A7000", "ARM7500", devices::kArm7500, 32, Iomd::Kind::kArm7500, "360", 4, 0, "360"},
    {"a7000p", "A7000+", "ARM7500FE", devices::kArm7500fe, 48, Iomd::Kind::kArm7500fe, "371", 8, 0, "371"},
};

int reference_clock(const Model& model) { return model.risc_pc() ? 24 : 32; }

} // namespace

std::span<const Model> models() { return kModels; }

const Model& find_model(std::string_view id) {
  const auto* found = std::ranges::find(kModels, id, &Model::id);
  return found != std::end(kModels) ? *found : kModels[0];
}

Board::Board(const Model& model, std::vector<std::uint8_t> rom, int ram_megabytes, int video_ram_megabytes, bool cdrom,
             emu::ControllerDefinition& controller)
    : model_(model), rom_(std::move(rom)), ram_(static_cast<std::size_t>(ram_megabytes) * kMegabyte),
      video_ram_(static_cast<std::size_t>(video_ram_megabytes) * kMegabyte),
      cpu_(*this, model.cpu, static_cast<int>(kTicksPerSecond / 1'000'000 / model.clock)), iomd_(model.controller),
      vidc_(reference_clock(model)),
      storage_({.super_io = true, .i82077 = true, .hard_disk = archimedes::HardDiskCable::Ide, .cdrom = cdrom},
               kTicksPerSecond),
      keyboard_(controller) {
  nothing_.fill(0xFF);
  // Two sockets, each for a module of one or two sides; no side is larger than 64 MB.
  const std::size_t side = ram_.size() <= 4 * kMegabyte    ? ram_.size()
                           : ram_.size() <= 32 * kMegabyte ? ram_.size() / 2
                                                           : ram_.size() / (ram_.size() >= 128 * kMegabyte ? 2 : 4);
  std::size_t start = 0;
  for (Bank& bank : banks_) {
    if (start < ram_.size()) {
      bank = {start, side};
      start += side;
    }
  }
  line_data_.reserve(std::size_t{4} * 4096);
  power_on();
}

void Board::power_on() {
  std::ranges::fill(ram_, std::uint8_t{0});
  std::ranges::fill(video_ram_, std::uint8_t{0});
  reset();
  iomd_.trigger_a(Iomd::kPowerOn);
}

void Board::reset() {
  const std::int64_t now = cpu_.time();
  iomd_.reset(now);
  iomd_.write(kRequestA, Iomd::kPowerOn, now);
  super_io_.reset();
  super_io_.run_to(now);
  storage_.reset(now);
  cpu_.reset();
  update_lines();
}

// ---- Memory ---------------------------------------------------------------------------------------------------------

Board::Memory Board::rom_memory(std::uint32_t physical) {
  const int bank = static_cast<int>(physical >> 24 & 1);
  // Bits 2 to 0 are the speed, in steps of a 32 MHz clock from seven, and bits 4 and 3 that of the rest of a burst
  // (Functional Specification, figure 4.1). The ARM7500 can have ROMs 16 bits wide, which take two accesses.
  constexpr std::array<std::int32_t, 4> kBurst = {0, 4 * 30, 3 * 30, 2 * 30};
  const unsigned control = iomd_.rom_control(bank);
  std::int32_t first = 7 * 30 - static_cast<std::int32_t>(std::min(control & 7u, 5u)) * 30;
  const std::int32_t burst = kBurst[control >> 3 & 3];
  std::int32_t next = burst == 0 ? first : burst;
  if (!model_.risc_pc() && (control & 0x40) != 0) {
    first += next;
    next *= 2;
  }
  if (bank != 0) {
    return {nothing_.data(), false, first, next};
  }
  return {rom_.data() + (physical & (rom_.size() - 1) & ~std::size_t{kPage - 1}), false, first, next};
}

Board::Memory Board::memory(std::uint32_t physical) {
  physical &= kPhysical;
  const std::uint32_t bank = physical >> 24;
  if (bank >= 0x10) {
    const Bank& side = banks_[physical >> 26 & 3];
    if (side.size == 0) {
      return {nothing_.data(), false, kDramFirst, kDramNext};
    }
    const std::size_t offset = physical & (side.size - 1) & ~std::size_t{kPage - 1};
    return {ram_.data() + side.start + offset, true, kDramFirst, kDramNext};
  }
  switch (bank) {
  case 0:
  case 1:
    return rom_memory(physical);
  case 2:
    // One bank alone answers for every other word of the wide setting. The ROM tries that first, to learn the size.
    if (video_ram_.empty() || (video_ram_.size() == kMegabyte && iomd_.wide_video_ram())) {
      return {nothing_.data(), false, kDramFirst, kDramNext};
    }
    return {video_ram_.data() + (physical & (video_ram_.size() - 1) & ~std::size_t{kPage - 1}), true, kDramFirst,
            kDramNext};
  case 3: {
    if (physical >= kVideoSpace && physical < kVideoEnd) {
      return {nullptr, false, kVideoTime, kVideoTime};
    }
    if ((physical & kPeripheral) == kIomdSpace) {
      return {nullptr, false, kControllerTime, kControllerTime};
    }
    if (physical >= kCombinedStart && physical < kCombinedEnd) {
      return {nullptr, false, kCombinedTime, kCombinedTime};
    }
    // The expansion cards' cycles, of 8 MHz clocks: slow, medium, fast and synchronous.
    constexpr std::array<std::int32_t, 4> kClocks = {7, 6, 5, 5};
    const std::int32_t time = kClocks[physical >> 19 & 3] * kOldClock;
    return {nullptr, false, time, time};
  }
  default: // the expansion cards' own space, with none in it
    return {nothing_.data(), false, 5 * kOldClock, 5 * kOldClock};
  }
}

std::uint8_t Board::peek(std::uint32_t address) {
  const auto physical = cpu_.physical(address);
  if (!physical) {
    return 0xFF;
  }
  const Memory page = memory(*physical);
  return page.bytes != nullptr ? page.bytes[*physical & (kPage - 1)] : std::uint8_t{0xFF};
}

void Board::poke(std::uint32_t address, std::uint8_t value) {
  if (const auto physical = cpu_.physical(address)) {
    const Memory page = memory(*physical);
    if (page.bytes != nullptr && page.writable) {
      page.bytes[*physical & (kPage - 1)] = value;
    }
  }
}

// ---- Devices --------------------------------------------------------------------------------------------------------

std::uint32_t Board::read_combined(std::uint32_t physical) {
  if (physical >= kFloppyDma) {
    return storage_.floppy().read(physical);
  }
  const int port = static_cast<int>(physical >> 2 & 0x3FF);
  const std::int64_t now = cpu_.time();
  if (port == kIdePort) {
    return storage_.ide().read_data(now);
  }
  if (port > kIdePort && port < kIdePort + 8) {
    return storage_.ide().read(port - kIdePort);
  }
  if (port == kIdeControl) {
    return storage_.ide().alternate_status();
  }
  std::uint8_t value = 0;
  if (super_io_.read(port, now, value)) {
    return value;
  }
  return storage_.floppy().read(physical);
}

void Board::write_combined(std::uint32_t physical, std::uint32_t value) {
  const auto byte = static_cast<std::uint8_t>(value);
  if (physical >= kFloppyDma) {
    storage_.floppy().write(physical, byte);
    return;
  }
  const int port = static_cast<int>(physical >> 2 & 0x3FF);
  const std::int64_t now = cpu_.time();
  if (port == kIdePort) {
    storage_.ide().write_data(static_cast<std::uint16_t>(value), now);
  } else if (port > kIdePort && port < kIdePort + 8) {
    storage_.ide().write(port - kIdePort, byte, now);
  } else if (port == kIdeControl) {
    storage_.ide().write_control(byte, now);
  } else if (!super_io_.write(port, byte, now)) {
    storage_.floppy().write(physical, byte);
  }
}

std::uint32_t Board::read_device(std::uint32_t physical, bool /*byte*/) {
  physical &= kPhysical;
  catch_up(cpu_.time());
  std::uint32_t value = 0xFFFFFFFF;
  if ((physical & kPeripheral) == kIomdSpace) {
    const std::uint32_t offset = physical & 0x1FC;
    if (offset == kPortRegister) {
      iomd_.set_index(!storage_.floppy().index_high());
      iomd_.set_i2c_data(cmos_.released());
    }
    value = iomd_.read(offset, cpu_.time());
  } else if ((physical & kPeripheral) == kButtonSpace) {
    // The Risc PC's mouse buttons in bits 6 to 4, low when down, and a VGA monitor's identity in bit 0.
    // Bit 7 is held low by the link that protects the CMOS memory. RISC OS puts its own settings there, when the sum is
    // wrong or Delete is held at power-on, only with the link away.
    const std::uint8_t buttons = keyboard_.buttons();
    value = 0xFFFFFFFE;
    if (model_.risc_pc()) {
      value &= ~(((buttons & devices::Ps2Mouse::kLeft) != 0 ? 0x40u : 0u) |
                 ((buttons & devices::Ps2Mouse::kMiddle) != 0 ? 0x20u : 0u) |
                 ((buttons & devices::Ps2Mouse::kRight) != 0 ? 0x10u : 0u));
    }
  } else if (physical >= kCombinedStart && physical < kCombinedEnd) {
    value = read_combined(physical);
  }
  update_lines();
  return value;
}

void Board::write_device(std::uint32_t physical, std::uint32_t value, bool /*byte*/) {
  physical &= kPhysical;
  catch_up(cpu_.time());
  if (physical >= kVideoSpace && physical < kVideoEnd) {
    vidc_.write(value);
  } else if ((physical & kPeripheral) == kIomdSpace) {
    const std::uint32_t offset = physical & 0x1FC;
    iomd_.write(offset, value, cpu_.time());
    if (offset == kPortRegister) {
      cmos_.drive(iomd_.i2c_pins());
    } else if (offset == kRomControlFirst || offset == kRomControlLast || offset == kRefresh) {
      cpu_.memory_changed();
    }
  } else if (physical >= kCombinedStart && physical < kCombinedEnd) {
    write_combined(physical, value);
  }
  exchange();
  update_lines();
}

void Board::update_lines() {
  archimedes::Floppy& floppy = storage_.floppy();
  iomd_.set_level_fiq(Iomd::kFloppyData, floppy.drq());
  iomd_.set_level_b(Iomd::kFloppy, floppy.intrq());
  iomd_.set_level_b(Iomd::kHardDisk, storage_.ide().interrupt());
  iomd_.set_level_b(Iomd::kSerial, super_io_.serial_interrupt());
  const bool index = !floppy.index_high();
  if (index && !index_) {
    iomd_.trigger_a(Iomd::kFloppyIndex);
  }
  index_ = index;
  cpu_.set_interrupts(iomd_.irq(), iomd_.fiq());
  cpu_.stop_at(next_event());
}

// ---- Time -----------------------------------------------------------------------------------------------------------

std::int64_t Board::next_event() const {
  return least(line_end_, input_time_, iomd_.next_event(), storage_.next_event(), vidc_.sound_event());
}

void Board::catch_up(std::int64_t time) {
  iomd_.run_to(time);
  storage_.run_to(time);
  run_sound(time);
}

void Board::run_sound(std::int64_t time) {
  while (vidc_.play_sound(time)) {
    const auto address = iomd_.sound_fetch();
    if (!address) {
      vidc_.fill_sound({});
      continue;
    }
    const Memory page = memory(*address);
    vidc_.fill_sound(page.bytes != nullptr
                         ? std::span<const std::uint8_t>(page.bytes + (*address & (kPage - 1)), Vidc20::kSoundBytes)
                         : std::span<const std::uint8_t>{});
  }
  while (disc_time_ <= time) {
    const auto sample = storage_.cd_playing() ? storage_.cd_sample() : std::array<std::int16_t, 2>{};
    vidc_.set_line_in(disc_time_, sample[0] / 2, sample[1] / 2);
    constexpr std::int64_t kDiscRate = 44'100;
    disc_time_ += kTicksPerSecond / kDiscRate;
    disc_remainder_ += kTicksPerSecond % kDiscRate;
    if (disc_remainder_ >= kDiscRate) {
      disc_remainder_ -= kDiscRate;
      ++disc_time_;
    }
  }
}

// Bytes between the ports and what is plugged into them.
void Board::exchange() {
  const std::int64_t now = cpu_.time();
  const auto serve = [now](SerialPort& port, auto& device) {
    if (const auto sent = port.take_sent()) {
      device.receive(*sent);
    }
    if (device.has_byte() && port.can_receive()) {
      port.receive(device.take_byte(), now);
    }
  };
  serve(iomd_.keyboard(), keyboard_.keyboard());
  if (!model_.risc_pc()) {
    serve(iomd_.mouse(), ps2_mouse_);
  }
}

void Board::run_input() {
  constexpr int kMicroseconds = static_cast<int>(kInputStep / kTicksPerMicrosecond);
  constexpr int kMostCounts = 6;
  input_time_ += kInputStep;
  keyboard_.keyboard().advance(kMicroseconds);
  const Keyboard::Movement movement = keyboard_.take_movement(kMostCounts);
  if (model_.risc_pc()) {
    iomd_.move_mouse(movement.x, movement.y);
  } else {
    ps2_mouse_.move(movement.x, -movement.y, keyboard_.buttons()); // it counts down as positive
    ps2_mouse_.advance(kMicroseconds);
  }
  const std::int64_t clocks = (cpu_.time() - cmos_time_) / kCmosClock;
  cmos_time_ += clocks * kCmosClock;
  cmos_.advance(static_cast<unsigned>(clocks));
}

// ---- The picture ----------------------------------------------------------------------------------------------------

void Board::fetch_line(int bytes) {
  line_data_.clear();
  auto left = static_cast<std::uint32_t>(bytes);
  const bool from_dram = iomd_.video_from_dram();
  while (left > 0) {
    const std::uint32_t address = iomd_.video_address();
    const std::uint32_t in_page = kPage - (address & (kPage - 1));
    const std::uint32_t count = least(left, in_page, iomd_.video_run());
    const Memory page = from_dram || video_ram_.empty()
                            ? memory(address)
                            : memory(0x02000000 | (address & static_cast<std::uint32_t>(video_ram_.size() - 1)));
    const std::uint8_t* const data = page.bytes != nullptr ? page.bytes : nothing_.data();
    const std::uint8_t* const from = data + (address & (kPage - 1));
    line_data_.insert(line_data_.end(), from, from + count);
    iomd_.video_advance(count);
    left -= count;
  }
}

void Board::begin_line() {
  iomd_.set_flyback(vidc_.flyback());
  const int bytes = vidc_.line_bytes();
  const bool on = iomd_.video_on();
  line_data_.clear();
  if (on && bytes > 0) {
    fetch_line(bytes);
  }
  std::int64_t dma = 0;
  if (on && vidc_.wants_cursor()) {
    const Memory page = memory(iomd_.cursor_address());
    const std::uint8_t* const data = page.bytes != nullptr ? page.bytes : nothing_.data();
    std::copy_n(data + (iomd_.cursor_address() & (kPage - 1)), cursor_.size(), cursor_.begin());
    iomd_.cursor_advance();
    dma += kQuadTime;
  }
  vidc_.draw_line(line_data_, cursor_, on);
  if (iomd_.video_from_dram()) {
    dma += static_cast<std::int64_t>(line_data_.size() / 16) * kQuadTime;
  }
  const std::int64_t length = vidc_.take_line_time();
  // What the DMA takes of the memory's time, the processor waits for as often as it wants the memory too.
  const std::int64_t used = std::min(cpu_.bus_time() - bus_time_, length);
  bus_time_ = cpu_.bus_time();
  cpu_.delay(std::min(dma, length) * used / length);
  line_end_ += length;
}

void Board::run_frame() {
  const std::int64_t start = cpu_.time();
  bool done = false;
  while (!done && cpu_.time() - start < kLongestFrame) {
    const std::int64_t next = next_event();
    if (cpu_.time() < next) {
      cpu_.run(next);
    }
    const std::int64_t now = cpu_.time();
    catch_up(now);
    if (input_time_ <= now) {
      run_input();
    }
    exchange();
    while (line_end_ <= now) {
      done = vidc_.next_line() || done;
      begin_line();
    }
    update_lines();
  }
}

void Board::sync_state(emu::StateArchive& archive) {
  archive.sync_array("RAM", std::span(ram_));
  if (!video_ram_.empty()) {
    archive.sync_array("VRAM", std::span(video_ram_));
  }
  archive.section("ARM", 1, [&] { cpu_.sync_state(archive); });
  iomd_.sync_state(archive);
  vidc_.sync_state(archive);
  super_io_.sync_state(archive);
  storage_.sync_state(archive);
  keyboard_.sync_state(archive);
  ps2_mouse_.sync_state(archive);
  archive.section("CMOS", 1, [&] { cmos_.sync_state(archive); });
  archive.sync("LineEnd", line_end_);
  archive.sync("LineBusTime", bus_time_);
  archive.sync("InputTime", input_time_);
  archive.sync("CmosTime", cmos_time_);
  archive.sync("DiscTime", disc_time_);
  archive.sync("DiscRemainder", disc_remainder_);
  archive.sync("FloppyIndex", index_);
  archive.sync_array("CursorLine", std::span(cursor_));
}

} // namespace vitrine::cores::riscpc
