// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/icd/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/snes/super_game_boy.h"

#include <algorithm>

namespace vitrine::cores::snes {

namespace {

constexpr int kOwnCrystal = 20'971'520; // the second one's
constexpr std::uint32_t kSeed = 0;
constexpr std::size_t kMostSteps = 0x10000;

// The control register's lowest bits: by how much the crystal is divided for the Game Boy.
constexpr std::array<std::uint8_t, 4> kDividers = {4, 5, 7, 9};
// The next two bits: with how many players the game is played, less one.
constexpr std::array<std::uint8_t, 4> kPlayers = {0, 1, 3, 3};

constexpr int kHeaderMessages = 6;
constexpr std::uint16_t kHeader = 0x0104; // the logo, the title and the rest of what the messages bring
constexpr std::uint16_t kHeaderEnd = 0x0150;

} // namespace

SuperGameBoyBoard::SuperGameBoyBoard(bool second, std::span<const std::uint8_t> boot_rom,
                                     std::span<const std::uint8_t> game, int crystal)
    : chip_(second ? Chip::Model::Super2 : Chip::Model::Super, game_, unheard_),
      has_boot_rom_(boot_rom.size() == kBootRom), hz_(second ? kOwnCrystal : crystal), crystal_(crystal),
      divider_(hz_, crystal) {
  constexpr std::size_t kUsual = 4096;
  new_steps_.reserve(kUsual);
  steps_.reserve(kUsual);
  if (!game.empty()) {
    game_.insert(game);
  }
  if (has_boot_rom_) {
    chip_.set_boot_rom(boot_rom);
  }
  chip_.set_partner(this);
  chip_.set_sound_steps(&new_steps_);
}

void SuperGameBoyBoard::power_on() {
  divider_.reset();
  time_ = 0;
  steps_.clear();
  tiles_.fill(0xFF);
  read_row_ = 0;
  read_at_ = 0;
  control_ = 0;
  pads_.fill(0xFF);
  message_.fill(0);
  restart();
}

// The Game Boy starts anew, and with it what the ICD2 knows of it.
void SuperGameBoyBoard::restart() {
  due_ = 0;
  line_ = 0;
  write_row_ = 0;
  player_ = 0;
  p14_ = p15_ = true;
  message_ready_ = pulsed_ = wants_end_ = false;
  idle_ = true;
  byte_ = bits_ = bytes_ = 0;
  owed_ = 0;
  chip_.begin_sound_frame(0);
  game_.power_on();
  chip_.power_on(kSeed);
  for (Chip::SoundStep& step : new_steps_) { // what its start would have taken isn't waited for
    step.time = 0;
  }
  collect(time_);
}

// ---- time ----

void SuperGameBoyBoard::run(int clocks) {
  const std::int64_t start = time_;
  time_ += clocks;
  const int passed = divider_.take(clocks);
  if ((control_ & kRuns) == 0) {
    return;
  }
  if (owed_ != 0) { // it waits until the console has the header
    owe_header();
    return;
  }
  const int divided = kDividers[control_ & 3U];
  const int ahead = -due_ / 2;
  due_ += passed * 2;
  chip_.begin_sound_frame(0);
  while (due_ > 0) {
    due_ -= chip_.step() * divided;
  }
  chip_.finish_sound();
  collect(start + ahead);
}

void SuperGameBoyBoard::collect(std::int64_t start) {
  constexpr std::int64_t kClocks = 2; // of the undivided 4 MHz, in one of the steps' cycles
  const std::int64_t divided = kDividers[control_ & 3U];
  for (const Chip::SoundStep& step : new_steps_) {
    if (steps_.size() < kMostSteps) {
      steps_.push_back({start + step.time * kClocks * divided * crystal_ / hz_, step.left, step.right});
    }
  }
  new_steps_.clear();
}

// ---- the picture ----

// Each line goes into the tiles as the Game Boy sends it: bit 0 of a dot into the first byte, bit 1 into the second.
void SuperGameBoyBoard::line(std::span<const std::uint16_t, Chip::kWidth> pixels) {
  constexpr std::size_t kTile = 16;
  const std::size_t place = write_row_ * kRow + (line_ & 7U) * 2;
  for (std::size_t x = 0; x < pixels.size(); x += 8) {
    unsigned low = 0;
    unsigned high = 0;
    for (const std::uint16_t pixel : pixels.subspan(x, 8)) {
      low = low << 1 | (pixel & 1U);
      high = high << 1 | (pixel >> 1 & 1U);
    }
    tiles_[place + x / 8 * kTile] = static_cast<std::uint8_t>(low);
    tiles_[place + x / 8 * kTile + 1] = static_cast<std::uint8_t>(high);
  }
  if ((++line_ & 7U) == 0) {
    write_row_ = (write_row_ + 1U) % kRows;
  }
}

// ---- the buttons ----

unsigned SuperGameBoyBoard::choose_buttons(bool p14, bool p15) {
  if (p15 && !p15_) { // the next player's turn
    player_ = static_cast<std::uint8_t>((player_ + 1U) & kPlayers[control_ >> 4 & 3U]);
  }
  p14_ = p14;
  p15_ = p15;
  take_bit(p14, p15);
  return button_lines();
}

unsigned SuperGameBoyBoard::button_lines() const {
  if (p14_ && p15_) {
    return 0x0FU - player_;
  }
  const unsigned pad = pads_[player_];
  return 0x0FU & (p14_ ? 0x0FU : pad) & (p15_ ? 0x0FU : pad >> 4);
}

// ---- the messages ----

// Both lines low begin one. Then one of them alone falls for each bit, P14 for a nought and P15 for a one, and both
// rise between. After 128 bits comes a nought.
void SuperGameBoyBoard::take_bit(bool p14, bool p15) {
  if (!p14 && !p15) {
    idle_ = wants_end_ = false;
    pulsed_ = true;
    bits_ = bytes_ = 0;
    return;
  }
  if (idle_) {
    return;
  }
  if (p14 && p15) {
    pulsed_ = false;
    return;
  }
  if (pulsed_) { // a bit without the pause before it
    idle_ = true;
    wants_end_ = false;
    return;
  }
  pulsed_ = true;
  if (wants_end_) {
    if (p15) {
      message_ready_ = true;
      wants_end_ = false;
      idle_ = true;
    }
    return;
  }
  byte_ = static_cast<std::uint8_t>((p15 ? 0U : 0x80U) | byte_ >> 1);
  bits_ = (bits_ + 1U) & 7U;
  if (bits_ != 0) {
    return;
  }
  message_[bytes_] = byte_;
  bytes_ = static_cast<std::uint8_t>((bytes_ + 1U) % kMessage);
  wants_end_ = bytes_ == 0;
}

// The Game Boy's first program sends the cartridge's header in six messages: F1h and up, the sum of what follows, and
// fourteen bytes. Without that program they come from here, one as soon as the last is read.
void SuperGameBoyBoard::owe_header() {
  if (message_ready_) {
    return;
  }
  --owed_;
  if (owed_ == 0) {
    return;
  }
  constexpr std::size_t kBytes = kMessage - 2;
  const auto number = static_cast<std::size_t>(kHeaderMessages - owed_);
  unsigned sum = 0;
  for (std::size_t index = 0; index < kBytes; ++index) {
    const auto place = static_cast<std::uint16_t>(kHeader + number * kBytes + index);
    const std::uint8_t value = place < kHeaderEnd ? chip_.peek(place) : std::uint8_t{0};
    message_[index + 2] = value;
    sum += value;
  }
  message_[0] = static_cast<std::uint8_t>(0xF1 + number * 2);
  message_[1] = static_cast<std::uint8_t>(sum);
  message_ready_ = true;
}

// ---- the console's side ----

std::uint8_t SuperGameBoyBoard::read(std::uint32_t address, std::uint8_t open) {
  constexpr std::uint8_t kVersion = 0x21;
  const std::uint32_t place = address & 0xF80F;
  switch (place) {
  case 0x6000: // the line that the Game Boy is in, and the row that it writes
    return static_cast<std::uint8_t>((line_ & 0xF8U) | write_row_);
  case 0x6002:
    return message_ready_ ? 1 : 0;
  case 0x600F:
    return kVersion;
  case 0x7000:
    message_ready_ = false;
    break;
  default:
    break;
  }
  switch (place & 0xFFF0) {
  case 0x7000:
    return message_[place & 0x0F];
  case 0x7800: {
    const std::uint8_t value = tiles_[read_row_ * kRow + read_at_];
    read_at_ = static_cast<std::uint16_t>((read_at_ + 1U) % kRow);
    return value;
  }
  case 0x6000:
    return 0;
  default:
    return open;
  }
}

void SuperGameBoyBoard::write(std::uint32_t address, std::uint8_t value) {
  switch (const std::uint32_t place = address & 0xF80F; place) {
  case 0x6001:
    read_row_ = value % kRows;
    read_at_ = 0;
    break;
  case 0x6003:
    write_control(value);
    break;
  case 0x6004:
  case 0x6005:
  case 0x6006:
  case 0x6007:
    pads_[place - 0x6004] = value;
    chip_.set_button_lines(button_lines());
    break;
  default:
    break;
  }
}

void SuperGameBoyBoard::write_control(std::uint8_t value) {
  const std::uint8_t changed = control_ ^ value;
  control_ = value;
  if ((changed & kRuns) != 0) {
    restart();
    if ((value & kRuns) != 0 && !has_boot_rom_) {
      owed_ = kHeaderMessages + 1;
    }
  }
  player_ &= static_cast<std::uint8_t>(~kPlayers[value >> 4 & 3U]);
}

void SuperGameBoyBoard::sync_state(emu::StateArchive& archive) {
  archive.section("super_game_boy", 1, [&] {
    game_.sync_state(archive);
    chip_.sync_state(archive);
    divider_.sync_state(archive);
    archive.sync("time", time_);
    archive.sync("due", due_);
    archive.sync_array("tiles", std::span(tiles_));
    archive.sync("line", line_);
    archive.sync("write_row", write_row_);
    archive.sync("read_row", read_row_);
    archive.sync("read_at", read_at_);
    write_row_ %= kRows;
    read_row_ %= kRows;
    read_at_ %= kRow;
    archive.sync("control", control_);
    archive.sync_array("pads", std::span(pads_));
    archive.sync("player", player_);
    player_ %= static_cast<std::uint8_t>(pads_.size());
    archive.sync("p14", p14_);
    archive.sync("p15", p15_);
    archive.sync_array("message", std::span(message_));
    archive.sync("message_ready", message_ready_);
    archive.sync("idle", idle_);
    archive.sync("pulsed", pulsed_);
    archive.sync("wants_end", wants_end_);
    archive.sync("byte", byte_);
    archive.sync("bits", bits_);
    archive.sync("bytes", bytes_);
    bytes_ %= kMessage;
    archive.sync("owed", owed_);
    auto count = static_cast<std::uint32_t>(steps_.size());
    archive.sync("steps", count);
    steps_.resize(std::min<std::size_t>(count, kMostSteps));
    for (Step& step : steps_) {
      archive.sync("step_time", step.time);
      archive.sync("step_left", step.left);
      archive.sync("step_right", step.right);
    }
  });
}

} // namespace vitrine::cores::snes
