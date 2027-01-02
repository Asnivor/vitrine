// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The addresses are from Atari's "Technical Reference Manual: Tom & Jerry"; how long the accesses take, and the latch
// between the 68000 and the chips' long registers, from Budfolk's Atari Jaguar Almanac, measured on consoles.

#include "cores/jaguar/board.h"

#include <algorithm>
#include <memory>
#include <span>

#include "common/least.h"

namespace vitrine::cores::jaguar {
namespace {

constexpr int kSlice = 64;
constexpr int kRefreshTicks = 4;
constexpr std::uint32_t kJerryStart = 0xF10000;
constexpr std::uint32_t kEnd = 0xF20000;
constexpr std::uint32_t kLongMirror = 0x8000;

// The parts of Tom's and Jerry's addresses that are registers and memories of 32 bits.
constexpr bool is_long_register(std::uint32_t address) {
  const std::uint32_t offset = address & 0x7FFF;
  return address < kJerryStart ? offset >= 0x2000 : address < kEnd && address >= 0xF1A000 && address < 0xF1F000;
}

} // namespace

Board::Board(bool ntsc, int cd_clock_hz)
    : tom_(*this, objects_, ntsc ? Tom::kNtsc : Tom::kPal), jerry_(*this, ntsc),
      cd_unit_(cd_clock_hz != 0 ? std::make_unique<CdUnit>(*this, cd_clock_hz) : nullptr) {
  samples_.reserve(256);
}

void Board::power_on() {
  std::ranges::fill(memory_.ram(), std::uint8_t{0});
  objects_.power_on();
  gpu_.power_on();
  dsp_.power_on();
  reset();
}

void Board::reset() {
  objects_.reset();
  tom_.reset(end_);
  jerry_.reset(end_);
  if (cd_unit_)
    cd_unit_->reset(end_);
  if (memory_track_)
    memory_track_->power_on();
  gpu_.reset();
  dsp_.reset();
  blitter_.reset();
  start_ = refresh_ = end_;
  used_ = 0;
  open_row_ = -1;
  host_latch_ = 0;
  host_stopped_ = gpu_stands_ = false;
}

// ---- who has the bus ----

std::int64_t Board::begin_slice(std::int64_t now) {
  int owed = std::max(used_ - length(), 0);
  // A blit under way keeps the bus from one slice to the next: the 68000, which comes last, gets nothing of it.
  if (blitter_.busy())
    owed = std::max(owed, static_cast<int>(blitter_.time() - now));
  tom_.run_to(now);
  jerry_.run_to(now);
  std::int64_t next = least(now + kSlice, tom_.next_event(), jerry_.next_event());
  if (cd_unit_) {
    cd_unit_->run_to(now);
    next = std::min(next, cd_unit_->next_event());
  }
  start_ = now;
  end_ = std::max(now + 1, next);
  used_ = owed;
  if (refresh_ <= now) {
    used_ += kRefreshTicks;
    refresh_ = now + tom_.refresh_period();
  }
  if (used_ < length()) {
    if (const int objects = tom_.take_object_ticks(length() - used_); objects > 0) {
      used_ += objects;
      open_row_ = -1;
    }
  }
  dsp_.run(end_);
  return end_;
}

void Board::run_rest() {
  if (tom_.host_first()) {
    if (gpu_stands_)
      gpu_.set_time(std::max(gpu_.time(), end_));
    gpu_.run(end_);
    blitter_.set_time(std::max(blitter_.time(), end_));
    return;
  }
  gpu_stands_ = false;
  gpu_.run(end_);
  run_blitter(end_);
}

// It gets what the others have left, up to a moment in the slice.
void Board::run_blitter(std::int64_t end) {
  if (blitting_)
    return; // it is looking at itself
  if (!blitter_.busy() || tom_.host_first()) {
    blitter_.set_time(std::max(blitter_.time(), end));
    return;
  }
  // The others' share is put before it, for the slice is short.
  const std::int64_t from = std::max(blitter_.time(), start_ + used_);
  blitter_.set_time(from);
  blitting_ = true;
  blitter_.run(end);
  blitting_ = false;
  used_ += static_cast<int>(blitter_.time() - from); // with the ticks between two rows, too few for anyone else
}

int Board::row_ticks(std::uint32_t address) {
  const auto row = static_cast<std::int32_t>((address & (Memory::kRamSize - 1)) >> 11);
  if (row == open_row_)
    return 0;
  open_row_ = row;
  return tom_.row_change_ticks();
}

// `held` ticks of the bus; if the slice has none left, the access waits for the next.
int Board::take_bus(int ticks, int held, std::int64_t time) {
  if (used_ >= length())
    ticks += static_cast<int>(std::max<std::int64_t>(end_ - time, 0));
  used_ += held;
  return ticks;
}

int Board::gpu_wait(std::uint32_t address, int bytes, bool write, std::int64_t time) {
  address &= 0xFFFFFF;
  if (tom_.host_first())
    gpu_stands_ = true;
  // The bus has to come from whoever has it: at once from the blitter, after its cycle from the 68000.
  const int grant = blitter_.busy() ? 11 : host_stopped_ ? 14 : 23;
  int access = 2;
  if (address < Memory::kCartridgeStart) {
    access += row_ticks(address);
  } else if (address < Memory::kChipsStart) {
    access = tom_.rom_ticks(bytes);
  } else if (address >= kJerryStart) {
    access = write ? 14 : 28;
  }
  return write ? take_bus(access + 2, access, time) : take_bus(grant + access, access + 2, time);
}

// Jerry has only 16 lines to Tom, and a long word goes over them in two halves.
int Board::dsp_wait(std::uint32_t address, int bytes, bool write, std::int64_t time) {
  address &= 0xFFFFFF;
  const int halves = bytes > 2 ? 2 : 1;
  if (address >= kJerryStart && address < kEnd)
    return write ? 10 : 24;
  int access = 2;
  if (address < Memory::kCartridgeStart) {
    access += row_ticks(address);
  } else if (address < Memory::kChipsStart) {
    access = tom_.rom_ticks(2);
  }
  const int each = (host_stopped_ || blitter_.busy() ? 11 : 17) + access;
  return take_bus(write ? halves * 5 : halves * each, halves * (access + 3), time);
}

int Board::host_wait(std::uint32_t address, bool write) {
  address &= 0xFFFFFF;
  if (address < Memory::kCartridgeStart && !tom_.boot_everywhere())
    return (write ? 492 : 283) + (row_ticks(address) != 0 ? 450 : 0);
  if (address < Memory::kChipsStart)
    return 180 + 100 * tom_.rom_ticks(2);
  return 850;
}

int Board::blit_ticks(std::uint32_t address, int bytes, bool write) {
  address &= 0xFFFFFF;
  if (address < Memory::kCartridgeStart)
    return 2 + row_ticks(address);
  if (address < Memory::kChipsStart)
    return tom_.rom_ticks(bytes);
  if (address >= kJerryStart)
    return 8 * std::max(1, bytes / 2);
  const int unit = (address & kLongMirror) != 0 ? 4 : 2;
  return std::max(1, bytes / unit) * (write ? 1 : 2);
}

// ---- Tom's and Jerry's addresses ----

std::uint32_t Board::read_blitter(std::uint32_t address, std::int64_t time) {
  if ((address & 0xFFF) >= 0x300 || (address & 0xF00) != 0x200)
    return 0;
  run_blitter(std::min(time, end_)); // it may have finished since the slice began
  return blitter_.read(address & 0xFF);
}
void Board::write_blitter(std::uint32_t address, std::uint32_t value, std::int64_t time) {
  if ((address & 0xF00) == 0x200)
    blitter_.write(address & 0xFF, value, time);
}

std::uint32_t Board::read_dsp_side(std::uint32_t address) const {
  if (address >= 0xF1D000 && address < 0xF1F000)
    return wave_rom_[address >> 2 & 0x3FF];
  if (address >= 0xF1A148 && address < 0xF1A158)
    return jerry_.read_serial(address - 0xF1A148 + 8, dsp_.time());
  return 0;
}
void Board::write_dsp_side(std::uint32_t address, std::uint32_t value, std::int64_t time) {
  if (address >= 0xF1A148 && address < 0xF1A158)
    jerry_.write_serial(address - 0xF1A140, value, time);
}

std::uint32_t Board::read_long_register(std::uint32_t address, std::int64_t time) {
  address &= ~3U;
  if (address < kJerryStart) {
    const std::uint32_t offset = address & 0x7FFF;
    if (offset >= 0x3000 && offset < 0x4000)
      return gpu_.read_ram(offset);
    if (offset >= 0x2100 && offset < 0x2100 + Gpu::kRegistersSize)
      return gpu_.read_register(offset - 0x2100);
    return offset < 0x3000 ? read_blitter(offset, time) : 0;
  }
  if (address >= Dsp::kRamStart && address < 0xF1D000)
    return dsp_.read_ram(address);
  if (const std::uint32_t offset = address - Dsp::kRegisters; offset < Dsp::kRegistersSize)
    return dsp_.read_register(offset);
  return read_dsp_side(address);
}

void Board::write_long_register(std::uint32_t address, std::uint32_t value, std::int64_t time) {
  address &= ~3U;
  if (address < kJerryStart) {
    const std::uint32_t offset = address & 0x7FFF;
    if (offset >= 0x3000 && offset < 0x4000) {
      gpu_.write_ram(offset, value);
    } else if (offset >= 0x2100 && offset < 0x2100 + Gpu::kRegistersSize) {
      gpu_.write_register(offset - 0x2100, value);
    } else if (offset < 0x3000) {
      write_blitter(offset, value, time);
    }
    return;
  }
  if (address >= Dsp::kRamStart && address < 0xF1D000) {
    dsp_.write_ram(address, value);
  } else if (const std::uint32_t offset = address - Dsp::kRegisters; offset < Dsp::kRegistersSize) {
    dsp_.write_register(offset, value);
  } else {
    write_dsp_side(address, value, time);
  }
}

// 16 bits. A long register is read whole with its upper half, and written whole with its lower; the other half waits
// in a latch.
std::uint16_t Board::read_chip(std::uint32_t address, std::int64_t time) {
  if (is_long_register(address)) {
    if ((address & 2) == 0) {
      const std::uint32_t value = read_long_register(address, time);
      host_latch_ = value & 0xFFFF;
      return static_cast<std::uint16_t>(value >> 16);
    }
    return static_cast<std::uint16_t>(host_latch_);
  }
  if (address >= kEnd)
    return memory_.read<std::uint16_t>(address);
  const std::uint32_t offset = address & 0xFFFF;
  if (address >= kJerryStart)
    return jerry_.read(offset, time);
  if (offset < 0x100)
    return tom_.read(offset, time);
  if (offset >= 0x400 && offset < 0x800)
    return objects_.colours()[offset >> 1 & 0xFF];
  const std::uint32_t line = offset & 0x7FFF; // the line buffers, with their mirror
  if (line >= 0x800 && line < 0x2000 && (line & 0x7FF) < 0x5A0)
    return (line < 0x1000 ? objects_.line(0) : line < 0x1800 ? objects_.line(1) : objects_.back())[(line & 0x7FF) >> 1];
  return tom_.read(0, time);
}

void Board::write_chip(std::uint32_t address, std::uint16_t value, std::int64_t time) {
  if (is_long_register(address)) {
    if ((address & 2) == 0) {
      host_latch_ = value;
    } else {
      write_long_register(address, host_latch_ << 16 | value, time);
    }
    return;
  }
  if (address >= kEnd)
    return;
  const std::uint32_t offset = address & 0xFFFF;
  if (address >= kJerryStart) {
    jerry_.write(offset, value, time);
  } else if (offset < 0x100) {
    tom_.write(offset, value, time);
  } else if (offset >= 0x400 && offset < 0x800) {
    objects_.colours()[offset >> 1 & 0xFF] = value;
  } else if (const std::uint32_t line = offset & 0x7FFF; line >= 0x800 && line < 0x2000 && (line & 0x7FF) < 0x5A0) {
    (line < 0x1000   ? objects_.line(0)
     : line < 0x1800 ? objects_.line(1)
                     : objects_.back())[(line & 0x7FF) >> 1] = value;
  }
}

std::uint32_t Board::read_chip_long(std::uint32_t address, std::int64_t time) {
  if (is_long_register(address))
    return read_long_register(address, time);
  const std::uint32_t high = read_chip(address & ~1U, time);
  return high << 16 | read_chip((address & ~1U) + 2, time);
}
void Board::write_chip_long(std::uint32_t address, std::uint32_t value, std::int64_t time) {
  if (is_long_register(address)) {
    write_long_register(address, value, time);
    return;
  }
  write_chip(address & ~1U, static_cast<std::uint16_t>(value >> 16), time);
  write_chip((address & ~1U) + 2, static_cast<std::uint16_t>(value & 0xFFFF), time);
}

// ---- the CD unit's ----

std::uint32_t Board::read_cd_unit(std::uint32_t address, int bytes) {
  const std::uint32_t offset = address - CdUnit::kRegisters;
  if (bytes == 4) {
    const std::uint32_t high = cd_unit_->read(offset & ~3U);
    return high << 16 | cd_unit_->read((offset & ~3U) + 2);
  }
  const std::uint32_t half = cd_unit_->read(offset & ~1U);
  return bytes == 2 ? half : half >> ((offset & 1) != 0 ? 0 : 8) & 0xFF;
}

void Board::write_cd_unit(std::uint32_t address, std::uint32_t value, int bytes, std::int64_t time) {
  const std::uint32_t offset = address - CdUnit::kRegisters;
  if (bytes == 4) {
    cd_unit_->write(offset & ~3U, static_cast<std::uint16_t>(value >> 16), time);
    cd_unit_->write((offset & ~3U) + 2, static_cast<std::uint16_t>(value & 0xFFFF), time);
  } else {
    if (bytes == 1)
      value = (value & 0xFF) * 0x101;
    cd_unit_->write(offset & ~1U, static_cast<std::uint16_t>(value & 0xFFFF), time);
  }
}

// ---- the RISC processors' and the blitter's accesses ----

void Board::insert_memory_track(bool inserted) {
  constexpr std::int64_t kClock = 26'590'906;
  memory_track_ = inserted ? std::make_unique<devices::At29c010>(kClock) : nullptr;
}

std::uint32_t Board::read_memory_track(std::uint32_t address, int bytes, std::int64_t time) {
  constexpr std::uint32_t kNothing = 0xFF00FF00; // on the other lines
  const std::uint32_t place = address - Memory::kCartridgeStart;
  const auto shift = (4 - bytes - static_cast<int>(address & 3 & ~static_cast<std::uint32_t>(bytes - 1))) * 8;
  std::uint32_t both = kNothing | memory_.cartridge()[place & ~3U];
  // A half that the chip isn't on doesn't bother it.
  if (bytes == 4 || (address & 2) == 0)
    both |= std::uint32_t{memory_track_->read(place >> 2, time)} << 16;
  return bytes == 4 ? both : both >> shift & ((1U << 8 * bytes) - 1);
}

void Board::write_memory_track(std::uint32_t address, std::uint32_t value, int bytes, std::int64_t time) {
  const std::uint32_t place = (address - Memory::kCartridgeStart) >> 2;
  if (bytes == 4) {
    memory_track_->write(place, static_cast<std::uint8_t>(value >> 16 & 0xFF), time);
  } else if ((address & 2) == 0) {
    memory_track_->write(place, static_cast<std::uint8_t>(value & 0xFF), time);
  }
}

std::uint32_t Board::read(std::uint32_t address, int bytes) {
  address &= 0xFFFFFF;
  if (is_memory_track(address))
    return read_memory_track(address, bytes, start_);
  if (is_cd_unit(address))
    return read_cd_unit(address, bytes);
  if (address < Memory::kChipsStart) {
    return bytes == 4   ? memory_.read<std::uint32_t>(address)
           : bytes == 2 ? memory_.read<std::uint16_t>(address)
                        : memory_.read<std::uint8_t>(address);
  }
  if (bytes == 4)
    return read_chip_long(address, start_);
  const std::uint32_t both = is_long_register(address)
                                 ? read_long_register(address, start_) >> ((address & 2) != 0 ? 0 : 16) & 0xFFFF
                                 : read_chip(address & ~1U, start_);
  return bytes == 2 ? both : both >> ((address & 1) != 0 ? 0 : 8) & 0xFF;
}

void Board::write(std::uint32_t address, std::uint32_t value, int bytes) {
  address &= 0xFFFFFF;
  if (is_cd_unit(address)) {
    write_cd_unit(address, value, bytes, start_);
  } else if (is_memory_track(address)) {
    write_memory_track(address, value, bytes, start_);
  } else if (address < Memory::kChipsStart) {
    if (bytes == 4) {
      memory_.write<std::uint32_t>(address, value);
    } else if (bytes == 2) {
      memory_.write<std::uint16_t>(address, static_cast<std::uint16_t>(value & 0xFFFF));
    } else {
      memory_.write<std::uint8_t>(address, static_cast<std::uint8_t>(value & 0xFF));
    }
  } else if (bytes == 4) {
    write_chip_long(address, value, start_);
  } else if (bytes == 2) {
    write_chip(address & ~1U, static_cast<std::uint16_t>(value & 0xFFFF), start_);
  } else {
    host_write_byte(address, static_cast<std::uint8_t>(value & 0xFF), start_);
  }
}

std::uint64_t Board::blit_read(std::uint32_t address, int bytes) {
  if (bytes < 8)
    return read(address, bytes);
  if (address < Memory::kChipsStart && !is_cd_unit(address) && !is_memory_track(address))
    return memory_.read<std::uint64_t>(address);
  const std::uint64_t high = read(address, 4);
  return high << 32 | read(address + 4, 4);
}

void Board::blit_write(std::uint32_t address, int bytes, std::uint32_t value) { write(address, value, bytes); }

void Board::blit_write_phrase(std::uint32_t address, std::uint64_t value, std::uint64_t mask) {
  if (address < Memory::kChipsStart) {
    if (mask != ~std::uint64_t{0})
      value = (value & mask) | (memory_.read<std::uint64_t>(address) & ~mask);
    memory_.write<std::uint64_t>(address, value);
    return;
  }
  // The chips take long words, whole; one of which nothing is meant is left out.
  if (mask >> 32 != 0)
    write(address, static_cast<std::uint32_t>(value >> 32), 4);
  if ((mask & 0xFFFFFFFF) != 0)
    write(address + 4, static_cast<std::uint32_t>(value & 0xFFFFFFFF), 4);
}

// ---- the 68000's ----

std::uint16_t Board::host_read(std::uint32_t address, std::int64_t time) {
  address &= 0xFFFFFE;
  if (address >= Memory::kChipsStart)
    return read_chip(address, time);
  if (tom_.boot_everywhere())
    return memory_.read<std::uint16_t>(Memory::kBootStart | (address & (Memory::kBootSize - 1)));
  if (is_cd_unit(address))
    return cd_unit_->read(address - CdUnit::kRegisters);
  if (is_memory_track(address))
    return static_cast<std::uint16_t>(read_memory_track(address, 2, time));
  return memory_.read<std::uint16_t>(address);
}

void Board::host_write(std::uint32_t address, std::uint16_t value, std::int64_t time) {
  address &= 0xFFFFFE;
  if (address >= Memory::kChipsStart) {
    write_chip(address, value, time);
  } else if (is_cd_unit(address)) {
    cd_unit_->write(address - CdUnit::kRegisters, value, time);
  } else if (is_memory_track(address)) {
    write_memory_track(address, value, 2, time);
  } else {
    memory_.write<std::uint16_t>(address, value);
  }
}

void Board::host_write_byte(std::uint32_t address, std::uint8_t value, std::int64_t time) {
  address &= 0xFFFFFF;
  if (is_cd_unit(address)) {
    write_cd_unit(address, value, 1, time);
    return;
  }
  if (is_memory_track(address)) {
    write_memory_track(address, value, 1, time);
    return;
  }
  if (address < Memory::kChipsStart) {
    memory_.write<std::uint8_t>(address, value);
    return;
  }
  // The 68000 puts a byte on both halves of its bus, and the chips take 16 bits.
  write_chip(address & ~1U, static_cast<std::uint16_t>(value << 8 | value), time);
}

// ---- the tools' ----

std::uint8_t Board::peek(std::uint32_t address) const {
  address &= 0xFFFFFF;
  if (address < Memory::kChipsStart)
    return memory_.read<std::uint8_t>(address);
  const int shift = 24 - 8 * static_cast<int>(address & 3);
  if (address >= Gpu::kRamStart && address < Gpu::kRamStart + Gpu::kRamWords * 4)
    return static_cast<std::uint8_t>(gpu_.read_ram(address) >> shift & 0xFF);
  if (address >= Dsp::kRamStart && address < Dsp::kRamStart + Dsp::kRamWords * 4)
    return static_cast<std::uint8_t>(dsp_.read_ram(address) >> shift & 0xFF);
  if (address >= 0xF1D000 && address < 0xF1F000)
    return static_cast<std::uint8_t>(read_dsp_side(address) >> shift & 0xFF);
  if (address >= kEnd)
    return memory_.read<std::uint8_t>(address);
  if (address < 0xF00100) {
    const std::uint16_t value = tom_.read(address & 0xFE, start_);
    return static_cast<std::uint8_t>((address & 1) != 0 ? value & 0xFF : value >> 8);
  }
  return 0;
}

void Board::poke(std::uint32_t address, std::uint8_t value) {
  address &= 0xFFFFFF;
  const int shift = 24 - 8 * static_cast<int>(address & 3);
  const auto changed = [&](std::uint32_t old) {
    return (old & ~(0xFFU << shift)) | static_cast<std::uint32_t>(value) << shift;
  };
  if (address < Memory::kChipsStart) {
    memory_.write<std::uint8_t>(address, value);
  } else if (address >= Gpu::kRamStart && address < Gpu::kRamStart + Gpu::kRamWords * 4) {
    gpu_.write_ram(address, changed(gpu_.read_ram(address)));
  } else if (address >= Dsp::kRamStart && address < Dsp::kRamStart + Dsp::kRamWords * 4) {
    dsp_.write_ram(address, changed(dsp_.read_ram(address)));
  }
}

void Board::sync_state(emu::StateArchive& archive) {
  archive.section("jaguar_board", 1, [&] {
    archive.sync("start", start_);
    archive.sync("end", end_);
    archive.sync("refresh", refresh_);
    archive.sync("used", used_);
    archive.sync("open_row", open_row_);
    archive.sync("host_latch", host_latch_);
    archive.sync("host_stopped", host_stopped_);
    archive.sync("gpu_stands", gpu_stands_);
  });
  objects_.sync_state(archive);
  tom_.sync_state(archive);
  jerry_.sync_state(archive);
  if (cd_unit_)
    cd_unit_->sync_state(archive);
  if (memory_track_)
    memory_track_->sync_state(archive);
  gpu_.sync_state(archive);
  dsp_.sync_state(archive);
  blitter_.sync_state(archive);
}

} // namespace vitrine::cores::jaguar
