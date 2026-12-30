// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do_madam.{h,cpp} (the registers, the transfers, the matrix unit),
// license BSD-3-Clause, copyright-holders Angelo Salese

#include "cores/threedo/madam.h"

#include <limits>
#include <span>

namespace vitrine::cores::threedo {

namespace {

constexpr std::uint32_t kRevision = 0x01020200; // "Green", made for Panasonic
constexpr std::uint32_t kAddressBits = 0x3FFFFC;

constexpr std::uint32_t kDrawing = 1U << 4;
constexpr std::uint32_t kListDone = 1U << 6;

constexpr std::uint32_t kTransfers = 0x400;
constexpr std::uint32_t kMatrix = 0x600;
constexpr std::uint32_t kMatrixEnd = kMatrix + 4 * 40;

void combine(std::uint32_t& into, std::uint32_t value, std::uint32_t mask) { into = (into & ~mask) | (value & mask); }

// Half of a register that is written whole.
std::uint32_t half(std::uint32_t value, std::uint32_t offset) {
  return (offset & 4) != 0 ? value >> 16 : value & 0xFFFF;
}

} // namespace

void Madam::power_on() {
  cels.reset();
  memory_ = 0x51;
  control_ = slack_ = aborts_ = privileges_ = status_ = diagnosis_ = 0;
  positions_ = {};
  fences_ = {};
  protection_ = {};
  transfers_ = {};
  transfer(kDisplay, 0) = 0x200000;
  matrix_ = {};
  matrix_control_ = 0;
  players_start_ = paused_ = false;
}

bool Madam::is_sound(std::uint32_t offset) {
  if (offset < kTransfers || offset >= kMatrix)
    return false;
  const std::uint32_t channel = (offset - kTransfers) / 16;
  return channel < 13 || (channel >= 16 && channel < 20);
}

std::uint32_t Madam::read(std::uint32_t offset) const {
  offset &= 0x7FC;
  if (offset >= kTransfers && offset < kMatrix)
    return transfers_[(offset - kTransfers) / 4] & kAddressBits;
  if (offset >= kMatrix && offset < kMatrixEnd)
    return matrix_[(offset - kMatrix) / 4];
  if (offset >= 0x300 && offset < 0x400)
    return protection_[(offset - 0x300) / 4];
  if (offset >= 0x180 && offset < 0x200) { // two colours of a word, each in its own half
    const unsigned pair = (offset - 0x180) / 8 * 2;
    return cels.palette((offset & 4) != 0 ? pair : pair + 1);
  }
  if (offset >= 0x140 && offset < 0x160)
    return positions_[(offset - 0x140) / 4];
  switch (offset) {
  case 0x000:
    return kRevision;
  case 0x004:
    return memory_;
  case 0x008:
    return control_;
  case 0x00C:
    return slack_;
  case 0x020:
    return aborts_;
  case 0x024:
    return privileges_;
  case 0x028:
    return status_ | (cels.running() ? kDrawing : 0);
  case 0x040:
    return diagnosis_;
  case 0x110:
    return cels.control;
  case 0x120:
    return cels.ppmpc;
  case 0x130:
    return cels.pitches;
  case 0x134:
    return cels.clip;
  case 0x138:
    return cels.read_base;
  case 0x13C:
    return cels.write_base;
  case 0x230:
  case 0x234:
  case 0x238:
  case 0x23C:
    return half(fences_[(offset - 0x230) / 8], offset);
  case 0x270:
  case 0x274:
  case 0x278:
  case 0x27C:
    return half(fences_[2 + (offset - 0x270) / 8], offset);
  case 0x7F0:
    return matrix_control_;
  default:
    return 0; // the matrix unit has always finished
  }
}

void Madam::write(std::uint32_t offset, std::uint32_t value, std::uint32_t mask) {
  offset &= 0x7FC;
  if (offset >= kTransfers && offset < kMatrix) {
    std::uint32_t& address = transfers_[(offset - kTransfers) / 4];
    combine(address, value, mask);
    address &= kAddressBits;
    return;
  }
  if (offset >= kMatrix && offset < kMatrixEnd) {
    combine(matrix_[(offset - kMatrix) / 4], value, mask);
    return;
  }
  if (offset >= 0x300 && offset < 0x400) {
    combine(protection_[(offset - 0x300) / 4], value, mask);
    return;
  }
  if (offset >= 0x180 && offset < 0x1C0) {
    const unsigned pair = (offset - 0x180) / 4 * 2;
    if ((mask >> 16) != 0)
      cels.set_palette(pair, static_cast<std::uint16_t>(value >> 16));
    if ((mask & 0xFFFF) != 0)
      cels.set_palette(pair + 1, static_cast<std::uint16_t>(value & 0xFFFF));
    return;
  }
  if (offset >= 0x140 && offset < 0x160) {
    combine(positions_[(offset - 0x140) / 4], value, mask);
    return;
  }
  switch (offset) {
  case 0x004:
    combine(memory_, value, mask);
    break;
  case 0x008: {
    const bool was = reads_players();
    combine(control_, value, mask);
    players_start_ = players_start_ || (reads_players() && !was);
    break;
  }
  case 0x00C:
    combine(slack_, value, mask);
    break;
  case 0x020:
    combine(aborts_, value, mask);
    break;
  case 0x024:
    combine(privileges_, value, mask);
    break;
  case 0x028:
    combine(status_, value, mask);
    break;
  case 0x040:
    diagnosis_ = 1;
    break;
  case 0x100:
    cels.start(transfer(kCels, kLength)); // of this channel the first control block
    status_ &= ~(kListDone | kDrawing);
    paused_ = false;
    break;
  case 0x104:
    cels.stop();
    break;
  case 0x108:
    paused_ = false;
    break;
  case 0x10C:
    paused_ = true;
    break;
  case 0x110:
    combine(cels.control, value, mask);
    break;
  case 0x120:
    combine(cels.ppmpc, value, mask);
    break;
  case 0x130:
    combine(cels.pitches, value, mask);
    break;
  case 0x134:
    combine(cels.clip, value, mask);
    break;
  case 0x138:
    combine(cels.read_base, value, mask);
    break;
  case 0x13C:
    combine(cels.write_base, value, mask);
    break;
  case 0x218:
  case 0x21C:
    combine(fences_[(offset - 0x218) / 4], value, mask);
    break;
  case 0x238:
  case 0x23C:
    combine(fences_[2 + (offset - 0x238) / 4], value, mask);
    break;
  case 0x7F0:
    matrix_control_ |= value & mask;
    break;
  case 0x7F4:
    matrix_control_ &= ~(value & mask);
    break;
  case 0x7FC:
    multiply(value);
    break;
  default:
    break;
  }
}

int Madam::draw(Memory& memory) {
  const int ticks = cels.run_cel(memory);
  if (!cels.running())
    status_ |= kListDone;
  return ticks;
}

// Numbers of 16.16. The first 16 registers are a matrix, 16 to 19 a vector, 24 to 27 the last result but one and 28 to
// 31 the last.
void Madam::multiply(std::uint32_t kind) {
  constexpr std::size_t kVector = 16;
  constexpr std::size_t kBefore = 24;
  constexpr std::size_t kResult = 28;
  constexpr std::size_t kNear = 32;
  if (kind > 3)
    return;
  const std::size_t size = kind < 2 ? 4 : 3;
  for (std::size_t i = 0; i < size; ++i)
    matrix_[kBefore + i] = matrix_[kResult + i];
  if (kind == 0)
    return;

  const auto number = [this](std::size_t index) {
    return static_cast<std::uint64_t>(std::int64_t{static_cast<std::int32_t>(matrix_[index])});
  };
  std::array<std::uint64_t, 4> sums{};
  for (std::size_t row = 0; row < size; ++row) {
    for (std::size_t column = 0; column < size; ++column) {
      sums[row] += number(row * 4 + column) * number(kVector + column);
    }
  }
  if (kind == 3) { // the first two times the near plane's distance by the third
    const auto depth = static_cast<std::int64_t>(sums[2]);
    const auto near = static_cast<std::int64_t>(std::uint64_t{matrix_[kNear]} << 32 | matrix_[kNear + 1]);
    const bool divides = depth != 0 && !(depth == -1 && near == std::numeric_limits<std::int64_t>::min());
    const auto ratio = static_cast<std::uint64_t>(divides ? near / depth : 0);
    for (std::size_t i = 0; i < 2; ++i) {
      sums[i] = static_cast<std::uint64_t>(static_cast<std::int64_t>(sums[i] * ratio) >> 16);
    }
  }
  for (std::size_t i = 0; i < size; ++i) {
    matrix_[kResult + i] = static_cast<std::uint32_t>(sums[i] >> 16 & 0xFFFFFFFF);
  }
}

void Madam::sync_state(emu::StateArchive& archive) {
  cels.sync_state(archive);
  archive.section("madam", 1, [&] {
    archive.sync("memory", memory_);
    archive.sync("control", control_);
    archive.sync("slack", slack_);
    archive.sync("aborts", aborts_);
    archive.sync("privileges", privileges_);
    archive.sync("status", status_);
    archive.sync("diagnosis", diagnosis_);
    archive.sync_array("positions", std::span(positions_));
    archive.sync_array("fences", std::span(fences_));
    archive.sync_array("protection", std::span(protection_));
    archive.sync_array("transfers", std::span(transfers_));
    archive.sync_array("matrix", std::span(matrix_));
    archive.sync("matrix_control", matrix_control_);
    archive.sync("players_start", players_start_);
    archive.sync("paused", paused_);
  });
}

} // namespace vitrine::cores::threedo
