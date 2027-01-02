// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do.{h,cpp} (the memory map, the video RAM's own commands, the ports),
// license BSD-3-Clause, copyright-holders Angelo Salese, Wilbert Pol

#include "cores/threedo/board.h"

#include "common/least.h"
#include "devices/cpu/arm/arm32.inl"

#include <algorithm>
#include <initializer_list>
#include <string_view>

namespace vitrine::cores::threedo {

namespace {

// The processor's address space.
constexpr std::uint32_t kRomPage = 0x03000000;
constexpr std::uint32_t kSlowBus = 0x03100000; // the memory that keeps its contents, and a port
constexpr std::uint32_t kPort = 0x03180000;
constexpr std::uint32_t kVideoCommands = 0x03200000;
constexpr std::uint32_t kMadam = 0x03300000;
constexpr std::uint32_t kClio = 0x03400000;
constexpr std::uint32_t kDaughter = 0x0340C000; // a chip that the first players don't have, but answers
constexpr std::uint32_t kOverlaySize = 0x200000;

// What an access costs, in ticks. The memory's page mode gives a word a tick after the first; the ROM is eight bits
// wide on a slow bus.
constexpr int kFirstWord = 2;
constexpr int kNextWord = 1;
constexpr int kRomWord = 12;
constexpr int kDevice = 2;

constexpr std::uint32_t kPortStart = 4; // read bit by bit: 0, 0, 1, 0. With 5 the ROM would run its tests

constexpr int kTransferTicks = 8; // for each word from the drive
constexpr int kTransferCost = 2;  // of them the memory is busy for

std::vector<std::uint8_t> turn_words(std::span<const std::uint8_t> bytes, std::size_t size) {
  std::vector<std::uint8_t> words(size, 0xFF);
  if (bytes.empty())
    return words;
  for (std::size_t i = 0; i < size; ++i)
    words[i ^ 3] = bytes[i % bytes.size()]; // a smaller one shows again and again
  return words;
}

} // namespace

Board::Board(std::span<const std::uint8_t> rom, std::span<const std::uint8_t> kanji) {
  rom_ = turn_words(rom, kRomSize);
  const auto second = turn_words(kanji, kRomSize);
  rom_.insert(rom_.end(), second.begin(), second.end());
  std::ranges::copy(empty_nvram(), nvram_.begin());
  power_on();
}

std::vector<std::uint8_t> Board::empty_nvram() {
  std::vector<std::uint8_t> memory(kNvramSize);
  std::size_t at = 0;
  const auto put = [&](std::initializer_list<std::uint32_t> words) {
    for (const std::uint32_t word : words) {
      for (const int shift : {24, 16, 8, 0})
        memory[at++] = static_cast<std::uint8_t>(word >> shift);
    }
  };
  // The label: what it is, its name, its size, and where the files begin.
  constexpr std::uint32_t kAnchor = 0x84, kFree = 0x98, kHead = 0x14, kNone = 0xFFFFFFFF;
  put({0x015A5A5A, 0x5A5A0200});
  at = 0x28;
  std::ranges::copy(std::string_view("nvram"), memory.begin() + static_cast<std::ptrdiff_t>(at));
  at = 0x48;
  put({kNone, 1, kNvramSize, kNone - 1, 0, 1, 0, kAnchor, kNone, kNone, kNone, kNone, kNone, kNone, kNone});
  // A ring of blocks: kind, next, previous, size, size of its head. The first is fixed; the other is all that is free.
  put({0x855A02B6, kFree, kFree, kHead, kHead});
  put({0x7AA565BD, kAnchor, kAnchor, kNvramSize - kFree, kHead});
  return memory;
}

void Board::power_on() {
  std::ranges::fill(ram.bytes(), std::uint8_t{0});
  madam.power_on();
  clio.power_on();
  clio.drive.set_clock(kClock);
  display.reset();
  shift_out_ = kPortStart;
  shift_in_ = 0;
  row_ = {};
  colour_ = daughter_address_ = 0;
  players_done_ = 0;
  transfer_ticks_ = 0;
  next_timer_ = now_ * kFine + kFineTimer * clio.timer_period();
  ram.configure(madam.memory_setting());
  reset();
}

void Board::reset() {
  overlay_ = true;
  kanji_ = false;
  cpu.reset();
  update_interrupt();
}

// ---- time ----

std::int64_t Board::next_event() const {
  std::int64_t next = least(next_line_, next_sample_, next_timer_);
  next = (next + kFine - 1) / kFine;
  return players_done_ != 0 ? std::min(next, players_done_) : next;
}

// The sound processor and the drive, whose registers the processor may be about to use.
void Board::catch_up(std::int64_t until) {
  const std::int64_t ticks = until - now_;
  if (ticks <= 0)
    return;
  now_ = until;
  constexpr int kSoundClocks = 2;
  clio.dspp.run(static_cast<int>(ticks) * kSoundClocks, *this);
  clio.drive.run(static_cast<std::int32_t>(ticks));
  if (clio.transferring())
    transfer_sectors(ticks);
  clio.look();
}

void Board::transfer_sectors(std::int64_t ticks) {
  std::uint32_t& address = madam.transfer(Madam::kDrive, Madam::kToMemory);
  std::uint32_t& length = madam.transfer(Madam::kDrive, Madam::kLength);
  transfer_ticks_ += ticks;
  while (transfer_ticks_ >= kTransferTicks) {
    if ((length >> 31) != 0) {
      transfer_ticks_ = 0;
      clio.end_transfer();
      return;
    }
    if (!clio.drive.data_ready()) { // it waits for the next sector
      transfer_ticks_ = 0;
      return;
    }
    transfer_ticks_ -= kTransferTicks;
    std::uint32_t word = 0;
    for (int i = 0; i < 4; ++i)
      word = word << 8 | clio.drive.read_data();
    ram.write(address, word);
    address += 4;
    length -= 4;
    cpu.delay(kTransferCost);
  }
}

void Board::advance(std::int64_t until) {
  while (!field_over_) {
    const std::int64_t event = next_event();
    if (event > until)
      break;
    catch_up(event);
    const std::int64_t fine = event * kFine;
    if (next_timer_ <= fine) {
      clio.tick_timers();
      next_timer_ += kFineTimer * clio.timer_period();
    }
    if (next_sample_ <= fine) {
      take_sample();
      next_sample_ += kFineSample;
    }
    if (players_done_ != 0 && players_done_ <= event) {
      players_done_ = 0;
      madam.end_players();
      clio.raise(0, Clio::kPlayerInterrupt);
    }
    if (next_line_ <= fine) {
      next_line_ += kFineLine;
      begin_line();
    }
  }
  update_interrupt();
}

void Board::begin_line() {
  ++line_;
  const int lines = kLines + (field_ ? 1 : 0);
  if (line_ >= lines) {
    line_ = 0;
    field_ = !field_;
    display.end_field();
    field_over_ = true;
  }
  clio.begin_line(line_, field_);
  if (line_ == Display::kFirstLine)
    display.begin_field(madam.transfer(Madam::kDisplay, 0), madam.shows_list());
  if (line_ >= Display::kFirstLine) {
    display.set_shown(madam.shows_picture());
    display.draw_line(ram);
  }
}

void Board::take_sample() {
  const auto [left, right] = clio.dspp.take_output();
  clio.dspp.dac_tick();
  if (sample_count_ < samples_.size()) {
    const bool muted = clio.muted();
    samples_[sample_count_++] = {static_cast<std::int32_t>(now_ - field_start_), muted ? std::int16_t{0} : left,
                                 muted ? std::int16_t{0} : right};
  }
}

int Board::run_field() {
  field_over_ = false;
  sample_count_ = 0;
  field_start_ = now_;
  while (true) {
    advance(cpu.time());
    if (field_over_)
      break;
    if (madam.draws()) {
      if (clio.interrupting()) {
        madam.pause_cels(); // until the program says that it goes on
      } else {
        cpu.delay(madam.draw(ram));
        continue;
      }
    }
    cpu.run(next_event());
  }
  return static_cast<int>(now_ - field_start_);
}

// ---- controllers ----

void Board::set_players(std::span<const std::uint32_t> words) {
  players_.fill(0xFFFFFFFF);
  std::ranges::copy(words.first(std::min(words.size(), players_.size())), players_.begin());
}

// The controllers hang one behind the other on a serial line: a word goes out while another comes in. What comes in
// first is what went out, from the far end of nothing.
void Board::read_players() {
  polled_ = true;
  std::uint32_t& to = madam.transfer(Madam::kPlayers, Madam::kToMemory);
  std::uint32_t& length = madam.transfer(Madam::kPlayers, Madam::kLength);
  std::uint32_t& from = madam.transfer(Madam::kPlayers, Madam::kFromMemory);
  constexpr int kWordTicks = 2;
  int words = 0;
  for (; (length >> 31) == 0; ++words) {
    const auto word = static_cast<std::size_t>(words);
    std::uint32_t value = 0xFFFFFFFF;
    if (word == 0) {
      value = ram.read(from);
    } else if (word <= players_.size()) {
      value = players_[word - 1];
    }
    ram.write(to, value);
    to += 4;
    from += 4;
    length -= 4;
  }
  players_done_ = cpu.time() + std::int64_t{kWordTicks} * (words + 1);
}

// ---- the processor's accesses ----

Board::Page Board::memory(std::uint32_t physical) {
  if (physical < Memory::kSpace) {
    if (overlay_ && physical < kOverlaySize)
      return {nullptr, false, kRomWord, kRomWord};
    std::uint8_t* block = ram.block(physical);
    return {block == nullptr ? nullptr : block + (physical & 0xFF000), true, kFirstWord, kNextWord};
  }
  if (physical - kRomPage < kRomSize)
    return {rom_.data() + (kanji_ ? kRomSize : 0) + (physical & 0xFF000), false, kRomWord, kRomWord};
  if (physical - kSlowBus < kRomSize)
    return {nullptr, false, kRomWord, kRomWord};
  return {nullptr, false, kDevice, kDevice};
}

std::uint32_t Board::read_device(std::uint32_t address, bool /*byte*/) {
  const std::uint32_t page = address & 0xFFFF0000;
  if (address < Memory::kSpace) {
    if (!overlay_ || address >= kOverlaySize)
      return 0;
    const std::uint8_t* at = rom_.data() + (address & 0xFFFFC);
    return static_cast<std::uint32_t>(at[0] | at[1] << 8 | at[2] << 16) | static_cast<std::uint32_t>(at[3]) << 24;
  }
  if (address >= kDaughter && address < kDaughter + 0x10) {
    constexpr std::uint32_t kDaughterRevision = 0x03800000;
    switch (address & 0xC) {
    case 0:
      return kDaughterRevision;
    case 8:
      return daughter_address_;
    default:
      return 0;
    }
  }
  if (page == kClio) {
    const std::uint32_t offset = address & 0xFFFF;
    if (offset >= 0x4000)
      return 0;
    catch_up(cpu.time());
    clio.set_dot(static_cast<int>((now_ * kFine - (next_line_ - kFineLine)) * 1560 / kFineLine));
    const std::uint32_t value = clio.read(offset);
    after_write();
    return value;
  }
  if (page == kMadam) {
    const std::uint32_t offset = address & 0x7FC;
    if (Madam::is_sound(offset)) {
      catch_up(cpu.time());
      return clio.dspp.read_dma(static_cast<int>((offset - 0x400) / 16), static_cast<int>(offset / 4 & 3));
    }
    return madam.read(offset);
  }
  if (address >= 0x03140000 && address < 0x03180000)
    return nvram_[address / 4 % kNvramSize];
  if ((address & ~3U) == kPort) {
    const std::uint32_t bit = shift_out_ & 1;
    shift_out_ >>= 1;
    return bit;
  }
  if (page == kVideoCommands)
    return read_video_command(address & 0xFFFC);
  return 0;
}

void Board::write_device(std::uint32_t address, std::uint32_t value, bool byte) {
  const std::uint32_t mask = byte ? 0xFFU << (((address ^ 3) & 3) * 8) : 0xFFFFFFFF;
  const std::uint32_t page = address & 0xFFFF0000;
  if (address < Memory::kSpace) {
    if (overlay_ && address < kOverlaySize) { // any write puts the memory there
      overlay_ = false;
      cpu.memory_changed();
    }
    return;
  }
  if (address >= kDaughter && address < kDaughter + 0x10) {
    if ((address & 0xC) == 8)
      daughter_address_ = (daughter_address_ & ~mask) | (value & mask);
    return;
  }
  if (page == kClio) {
    const std::uint32_t offset = address & 0xFFFF;
    if (offset >= 0x4000)
      return;
    catch_up(cpu.time());
    clio.write(offset, value, mask);
    after_write();
    return;
  }
  if (page == kMadam) {
    const std::uint32_t offset = address & 0x7FC;
    if (Madam::is_sound(offset)) {
      catch_up(cpu.time());
      clio.dspp.write_dma(static_cast<int>((offset - 0x400) / 16), static_cast<int>(offset / 4 & 3), value & 0x3FFFFC);
      return;
    }
    const std::uint32_t setting = madam.memory_setting();
    madam.write(offset, value, mask);
    if (madam.memory_setting() != setting) {
      ram.configure(madam.memory_setting());
      cpu.memory_changed();
    }
    if (madam.take_player_start())
      read_players();
    if (!madam.reads_players())
      players_done_ = 0; // broken off
    if (madam.draws() || players_done_ != 0)
      cpu.stop_at(cpu.time());
    return;
  }
  if (address >= 0x03140000 && address < 0x03180000) {
    if ((mask & 0xFF) != 0)
      nvram_[address / 4 % kNvramSize] = static_cast<std::uint8_t>(value & 0xFF);
    return;
  }
  if ((address & ~3U) == kPort) {
    shift_in_ = shift_in_ << 1 | (value & 1);
    return;
  }
  if (page == kVideoCommands)
    write_video_command(address & 0xFFFC, value, mask);
}

// What an access to Clio may have led to.
void Board::after_write() {
  if (clio.take_timeout()) {
    madam.abort(Madam::kTimedOut);
    cpu.refuse_access();
  }
  if (clio.take_reset()) {
    overlay_ = true;
    kanji_ = false;
    cpu.reset();
  }
  if (clio.takes_kanji() != kanji_) {
    kanji_ = !kanji_;
    cpu.memory_changed();
  }
  if (clio.take_period_change()) {
    next_timer_ = cpu.time() * kFine + kFineTimer * clio.timer_period();
    cpu.stop_at(cpu.time());
  }
  update_interrupt();
}

// The video RAM moves whole rows of 2K through its serial register, and fills them with a colour.
std::uint32_t Board::read_video_command(std::uint32_t offset) {
  const std::uint32_t row = (offset & 0x7FC) << 9;
  switch (offset & 0xE000) {
  case 0x0000: {
    const std::span<const std::uint8_t> from = ram.video_ram().subspan(row, 4 * row_.size());
    for (std::size_t i = 0; i < row_.size(); ++i) {
      row_[i] = static_cast<std::uint32_t>(from[4 * i] | from[4 * i + 1] << 8 | from[4 * i + 2] << 16) |
                static_cast<std::uint32_t>(from[4 * i + 3]) << 24;
    }
    return 0;
  }
  case 0x2000:
    return colour_;
  default:
    return 0;
  }
}

void Board::write_video_command(std::uint32_t offset, std::uint32_t value, std::uint32_t mask) {
  const std::uint32_t row = (offset & 0x7FC) << 9;
  const std::uint32_t command = offset & 0xE000;
  if (command == 0x2000) {
    colour_ = (colour_ & ~mask) | (value & mask);
    return;
  }
  if (command != 0x0000 && command != 0x4000)
    return;
  const std::span<std::uint8_t> to = ram.video_ram().subspan(row, 4 * row_.size());
  for (std::size_t i = 0; i < to.size(); ++i) {
    const std::uint32_t source = command == 0 ? row_[i / 4] : colour_;
    const auto bits = static_cast<std::uint8_t>(value >> 8 * (i % 4) & 0xFF); // which of a word's planes are written
    const auto byte = static_cast<std::uint8_t>(source >> 8 * (i % 4) & 0xFF);
    to[i] = static_cast<std::uint8_t>((to[i] & ~bits) | (byte & bits));
  }
}

// ---- the tools ----

std::uint8_t Board::peek(std::uint32_t address) const {
  const std::uint32_t at = address ^ 3;
  if (address < Memory::kSpace) {
    if (overlay_ && address < kOverlaySize)
      return rom_[at & 0xFFFFF];
    const std::uint8_t* block = ram.block(address);
    return block == nullptr ? std::uint8_t{0} : block[at & 0xFFFFF];
  }
  if (address - kRomPage < kRomSize)
    return rom_[(kanji_ ? kRomSize : 0) + (at & 0xFFFFF)];
  if (address >= 0x03140000 && address < 0x03180000)
    return (at & 3) == 0 ? nvram_[address / 4 % kNvramSize] : std::uint8_t{0};
  if ((address & 0xFFFFF800) == kMadam && !Madam::is_sound(address & 0x7FC))
    return static_cast<std::uint8_t>(madam.read(address & 0x7FC) >> 8 * (at & 3) & 0xFF);
  return 0;
}

void Board::poke(std::uint32_t address, std::uint8_t value) {
  if (address < Memory::kSpace) {
    if (std::uint8_t* block = ram.block(address); block != nullptr)
      block[(address ^ 3) & 0xFFFFF] = value;
  } else if (address >= 0x03140000 && address < 0x03180000 && (address & 3) == 3) {
    nvram_[address / 4 % kNvramSize] = value;
  }
}

void Board::sync_state(emu::StateArchive& archive) {
  cpu.sync_state(archive);
  madam.sync_state(archive);
  clio.sync_state(archive);
  display.sync_state(archive);
  archive.section("board", 1, [&] {
    archive.sync_array("ram", ram.bytes());
    archive.sync_array("nvram", std::span(nvram_));
    archive.sync("overlay", overlay_);
    archive.sync("kanji", kanji_);
    archive.sync("shift_out", shift_out_);
    archive.sync("shift_in", shift_in_);
    archive.sync_array("row", std::span(row_));
    archive.sync("colour", colour_);
    archive.sync("daughter_address", daughter_address_);
    archive.sync("now", now_);
    archive.sync("next_line", next_line_);
    archive.sync("next_sample", next_sample_);
    archive.sync("next_timer", next_timer_);
    archive.sync("players_done", players_done_);
    archive.sync("transfer_ticks", transfer_ticks_);
    archive.sync("line", line_);
    archive.sync("field", field_);
    archive.sync_array("players", std::span(players_).first(4)); // given anew before each frame
  });
  if (archive.is_reading()) {
    ram.configure(madam.memory_setting());
    cpu.memory_changed();
    update_interrupt();
  }
}

} // namespace vitrine::cores::threedo

template class vitrine::devices::Arm32<vitrine::cores::threedo::Board>;
