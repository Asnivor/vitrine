// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/xa.h"

#include <algorithm>

namespace vitrine::cores::psx {
namespace {

// Numerical filter coefficients from psx-spx CDROM Format, ordered
// newest to oldest for each of the seven 44.1 kHz output phases.
constexpr int kFilter[7][29] = {
    {0, 0, 0, 0, 0, -2, 10, -34, 65, -84, 52, 9, -266, 1024, -2680,
     9036, 26516, -6016, 3021, -1571, 848, -365, 107, 10, -16, 17, -8, 3, -1},
    {0, 0, 0, -2, 0, 3, -19, 60, -75, 162, -227, 306, -67, -615, 3229,
     29883, -4532, 2488, -1471, 882, -424, 166, -27, 5, 6, -8, 3, -1, 0},
    {0, 0, -1, 3, -2, -5, 31, -74, 179, -402, 689, -926, 1272, -1446, 31033,
     -1446, 1272, -926, 689, -402, 179, -74, 31, -5, -2, 3, -1, 0, 0},
    {0, -1, 3, -8, 6, 5, -27, 166, -424, 882, -1471, 2488, -4532, 29883, 3229,
     -615, -67, 306, -227, 162, -75, 60, -19, 3, 0, -2, 0, 0, 0},
    {-1, 3, -8, 17, -16, 10, 107, -365, 848, -1571, 3021, -6016, 26516, 9036, -2680,
     1024, -266, 9, 52, -84, 65, -34, 10, -1, 0, 1, 0, 0, 0},
    {2, -8, 16, -35, 43, 26, -235, 635, -1352, 2810, -5882, 21472, 15367, -4681, 2062,
     -839, 347, -68, -23, 70, -35, 17, -5, 0, 0, 0, 0, 0, 0},
    {-5, 17, -35, 70, -23, -68, 347, -839, 2062, -4681, 15367, 21472, -5882, 2810, -1352,
     635, -235, 26, 43, -35, 16, -8, 2, 0, 0, 0, 0, 0, 0},
};

} // namespace

void Xa::reset() {
  last_ = older_ = {};
  history_.fill(0);
  phase_ = cursor_ = head_ = count_ = 0;
}

int Xa::predict(unsigned side, int residual, unsigned filter) {
  constexpr int kRecent[] = {0, 60, 115, 98};
  constexpr int kOlder[] = {0, 0, -52, -55};
  const int prediction = last_[side] * kRecent[filter] + older_[side] * kOlder[filter];
  older_[side] = last_[side];
  last_[side] = std::clamp(residual + ((prediction + 32) >> 6), -32768, 32767);
  return last_[side];
}

void Xa::push(Stereo pair) {
  history_[cursor_] = static_cast<std::int16_t>(pair[0]);
  history_[cursor_ + 32] = static_cast<std::int16_t>(pair[1]);
  cursor_ = (cursor_ + 1) & 31;
  if (++phase_ != 6) {
    return;
  }
  phase_ = 0;
  for (const auto& filter : kFilter) {
    const unsigned at = (head_ + count_) & 16383;
    for (unsigned side = 0; side < 2; ++side) {
      int total = 0;
      for (unsigned i = 0; i < 29; ++i) {
        const unsigned pos = (cursor_ - 1 - i) & 31;
        total += (filter[i] * history_[side * 32 + pos]) >> 15;
      }
      fifo_[2 * at + side] = static_cast<std::int16_t>(std::clamp(total, -32768, 32767));
    }
    ++count_;
  }
}

void Xa::decode(std::span<const std::uint8_t, 2352> sector) {
  const unsigned coding = sector[19];
  const bool stereo = (coding & 1) != 0;
  const bool slow = (coding & 4) != 0;
  const bool wide = (coding & 16) != 0;
  const unsigned units = wide ? 4 : 8;
  const unsigned pairs = 18 * units * 28 * (slow ? 2 : 1) / (stereo ? 2 : 1);
  if (count_ + pairs / 6 * 7 > fifo_.size() / 2) {
    return;
  }
  for (unsigned group = 0; group < 18; ++group) {
    const auto data = sector.subspan(24 + 128 * group, 128);
    for (unsigned unit = 0; unit < units; unit += stereo ? 2 : 1) {
      std::array<Stereo, 28> samples{};
      for (unsigned side = 0; side < (stereo ? 2u : 1u); ++side) {
        const unsigned lane = unit + side;
        const unsigned header = data[4 + lane];
        const unsigned shift = (header & 15) <= 12 ? header & 15 : 9;
        for (unsigned i = 0; i < samples.size(); ++i) {
          const unsigned byte = data[16 + i * 4 + (wide ? lane : lane / 2)];
          const unsigned raw = wide ? byte << 8 : (byte >> ((lane & 1) * 4)) << 12;
          const int residual = static_cast<std::int16_t>(raw) >> shift;
          samples[i][side] = predict(side, residual, (header >> 4) & 3);
        }
      }
      for (auto pair : samples) {
        if (!stereo) {
          pair[1] = pair[0];
        }
        push(pair);
        if (slow) {
          push(pair);
        }
      }
    }
  }
}

Xa::Stereo Xa::sample() {
  if (!count_) {
    return {};
  }
  const Stereo pair{fifo_[head_ * 2], fifo_[head_ * 2 + 1]};
  head_ = (head_ + 1) & 16383;
  --count_;
  return pair;
}

void Xa::sync_state(emu::StateArchive& archive) {
  archive.section("XA", 1, [&] {
    archive.sync_array("last", std::span(last_));
    archive.sync_array("older", std::span(older_));
    archive.sync_array("history", std::span(history_));
    archive.sync_array("fifo", std::span(fifo_));
    archive.sync("phase", phase_);
    archive.sync("cursor", cursor_);
    archive.sync("head", head_);
    archive.sync("count", count_);
  });
}

} // namespace vitrine::cores::psx
