// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mtx/mtx_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::mtx {

namespace {

constexpr std::size_t kNameRecord = 18;   // as LOAD reads it
constexpr int kGapTstates = 3'500'000 / 2;  // between records: the ROM's half-second wait

bool printable(std::uint8_t c) { return c >= 0x20 && c < 0x7F; }

} // namespace

devices::TapeBlock mtx_record(std::span<const std::uint8_t> data, std::string title) {
  devices::TapeBlock b;
  b.type = devices::TapeBlockType::TurboSpeedData;
  b.data.assign(data.begin(), data.end());
  b.initial_level = true;
  b.periods.reserve(2 * kLeaderCycles + 2 + data.size() * 16 + 1);
  for (int i = 0; i < kLeaderCycles; ++i) {
    b.add_period(kPeriodTstates, false);
    b.add_period(kPeriodTstates, true);
  }
  // the sync: the leader's last high half goes on a period more, then low for three
  b.periods.back() += kPeriodTstates;
  b.add_period(3 * kPeriodTstates, false);
  for (const auto byte : data) {
    for (int bit = 0; bit < 8; ++bit) {
      const int n = ((byte >> bit) & 1) != 0 ? 2 : 1;
      b.add_period(n * kPeriodTstates, true);
      b.add_period(n * kPeriodTstates, false);
    }
  }
  b.add_period(kGapTstates, true);
  b.add_info(devices::TapeInfo::Title, std::move(title));
  b.add_info(devices::TapeInfo::DataLength, std::to_string(data.size()));
  b.add_info(devices::TapeInfo::PulseLength, std::to_string(kPeriodTstates));
  return b;
}

std::optional<std::vector<std::uint8_t>> write_mtx_tape(std::span<const devices::TapeBlock> blocks) {
  std::vector<std::uint8_t> result;
  for (const auto& block : blocks) {
    if (!block.recorded && !block.data.empty()) {
      result.insert(result.end(), block.data.begin(), block.data.end());
      continue;
    }
    if (!block.recorded) {
      return std::nullopt;
    }

    const auto runs = devices::tape_signal(std::vector<devices::TapeBlock>{block});
    std::size_t sync = runs.size();
    for (std::size_t i = 0; i + 1 < runs.size(); ++i) {
      if (runs[i].level && runs[i + 1].level == false && runs[i].tstates >= 1200 && runs[i].tstates <= 1700 &&
          runs[i + 1].tstates >= 2000 && runs[i + 1].tstates <= 2400) {
        sync = i + 1;
        break;
      }
    }
    if (sync == runs.size()) {
      return std::nullopt;
    }

    std::vector<std::uint8_t> decoded;
    std::size_t at = sync + 1;
    while (at + 15 < runs.size()) {
      std::uint8_t byte = 0;
      for (int bit = 0; bit < 8; ++bit) {
        if (at + 1 >= runs.size() || runs[at].level == false || runs[at + 1].level == true) {
          at = runs.size();
          break;
        }
        const std::int64_t pair = runs[at].tstates + runs[at + 1].tstates;
        if (pair >= 2600 && pair <= 3200) {
          byte |= static_cast<std::uint8_t>(1 << bit);
        } else if (pair < 1200 || pair > 1700) {
          at = runs.size();
          break;
        }
        at += 2;
      }
      if (at == runs.size()) {
        break;
      }
      decoded.push_back(byte);
    }
    if (decoded.empty()) {
      return std::nullopt;
    }
    result.insert(result.end(), decoded.begin(), decoded.end());
  }
  return result.empty() ? std::nullopt : std::optional<std::vector<std::uint8_t>>(std::move(result));
}

std::string mtx_tape_name(std::span<const std::uint8_t> data) {
  if (data.size() < kNameRecord) {
    return {};
  }
  std::string name;
  for (std::size_t i = 1; i < 16; ++i) {
    if (!printable(data[i])) {
      return {};
    }
    name.push_back(static_cast<char>(data[i]));
  }
  while (!name.empty() && name.back() == ' ') {
    name.pop_back();
  }
  return name;
}

void MtxTapeStream::load(std::span<const std::uint8_t> data) {
  data_.assign(data.begin(), data.end());
  pos_ = 0;
  playing_ = false;
  half_ = 0;
}

void MtxTapeStream::eject() {
  data_.clear();
  pos_ = 0;
  playing_ = false;
}

void MtxTapeStream::rewind() {
  pos_ = 0;
  playing_ = false;
}

void MtxTapeStream::play(std::int64_t cycle) {
  if (playing_ || data_.empty()) {
    return;
  }
  playing_ = true;
  half_ = kLeadIn;
  half_start_ = cycle;
}

void MtxTapeStream::stop(std::int64_t cycle) {
  if (!playing_) {
    return;
  }
  level(cycle);
  if (half_ >= kData) {
    // the bytes read: the ROM stops the motor as soon as it has timed its last byte's last bit, which it times
    // by its high half (its sync is the leader's long last half, so it is a half behind the bit pairs): a byte
    // whose last half has begun has been read
    pos_ = std::min(data_.size(), pos_ + static_cast<std::size_t>((half_ - kData + 1) / 16));
  }
  playing_ = false;
}

std::int64_t MtxTapeStream::half_length(std::int64_t half) const {
  if (half == kLeadIn) {
    return 10 * kPeriodCycles;
  }
  if (half < kSync) {
    return half == kSync - 1 ? 2 * kPeriodCycles : kPeriodCycles;
  }
  if (half == kSync) {
    return 3 * kPeriodCycles;
  }
  const auto k = half - kData;
  const auto byte = pos_ + static_cast<std::size_t>(k / 16);
  if (byte >= data_.size()) {
    return 0;
  }
  const int bit = (data_[byte] >> ((k % 16) / 2)) & 1;
  return (bit != 0 ? 2 : 1) * kPeriodCycles;
}

bool MtxTapeStream::half_level(std::int64_t half) const {
  if (half == kLeadIn) {
    return true;
  }
  if (half < kSync) {
    return ((half - kLeader) & 1) != 0;  // the leader: low, then high
  }
  if (half == kSync) {
    return false;
  }
  const auto k = half - kData;
  if (pos_ + static_cast<std::size_t>(k / 16) >= data_.size()) {
    return true;
  }
  return (k & 1) == 0;  // each bit: high, then low
}

bool MtxTapeStream::level(std::int64_t cycle) {
  if (!playing_) {
    return true;
  }
  for (;;) {
    const auto len = half_length(half_);
    if (len == 0 || half_start_ + len > cycle) {
      break;
    }
    half_start_ += len;
    ++half_;
  }
  return half_level(half_);
}

std::int64_t MtxTapeStream::next_edge() const {
  if (!playing_) {
    return kNever;
  }
  const auto len = half_length(half_);
  return len == 0 ? kNever : half_start_ + len;
}

void MtxTapeStream::advance(std::int64_t cycle, std::int64_t cycles) {
  level(cycle);
  const auto edge = next_edge();
  if (!playing_ || edge == kNever || cycles <= 0) {
    return;
  }
  half_start_ -= std::min(cycles, edge - cycle - 1);  // (never past the edge)
}

std::span<const std::uint8_t> MtxTapeStream::take(std::size_t count) {
  const auto n = std::min(count, data_.size() - pos_);
  const auto out = std::span<const std::uint8_t>(data_).subspan(pos_, n);
  pos_ += n;
  return out;
}

void MtxTapeStream::sync_state(emu::StateArchive& ar) {
  ar.section("mtx_tape", 1, [&] {
    auto pos = static_cast<std::uint64_t>(pos_);
    ar.sync("pos", pos);
    pos_ = static_cast<std::size_t>(pos);
    ar.sync("playing", playing_);
    ar.sync("half", half_);
    ar.sync("half_start", half_start_);
  });
}

} // namespace vitrine::cores::mtx
