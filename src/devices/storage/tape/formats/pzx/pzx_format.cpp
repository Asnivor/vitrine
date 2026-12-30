// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Media/Tape/PZX/PzxConverter.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// .pzx: http://zxds.raxoft.cz/docs/pzx.txt - tagged blocks of pulses, data and pauses.

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>

namespace vitrine::devices {

namespace {

bool tag_is(std::span<const std::uint8_t> d, std::size_t at, const char* tag) {
  for (std::size_t i = 0; i < 4; ++i) {
    if (std::toupper(d[at + i]) != tag[i]) {
      return false;
    }
  }
  return true;
}

} // namespace

bool is_pzx(std::span<const std::uint8_t> data) { return data.size() >= 4 && tag_is(data, 0, "PZXT"); }

std::vector<TapeBlock> read_pzx(std::span<const std::uint8_t> data) {
  using namespace tape_detail;
  if (!is_pzx(data)) {
    throw TapeFormatError("this is not a PZX file");
  }
  // Split into blocks first: tag, size, body.
  std::vector<std::vector<std::uint8_t>> raw;
  for (std::size_t pos = 0; pos < data.size();) {
    if (pos > data.size() || data.size() - pos < 8) {
      throw TapeFormatError("a PZX block has no complete header");
    }
    const int signed_size = int32(data, pos + 4);
    if (signed_size < 0) {
      throw TapeFormatError("a PZX block has a negative length");
    }
    const auto size = static_cast<std::size_t>(signed_size);
    if (size > data.size() - pos - 8) {
      throw TapeFormatError("a PZX block runs past the end of the file");
    }
    raw.push_back(bytes(data, pos, 8 + size));
    pos += 8 + size;
  }

  std::vector<TapeBlock> blocks;
  for (const auto& b : raw) {
    if (b.size() < 8) {
      continue;
    }
    std::size_t pos = 8;
    const auto size = static_cast<std::size_t>(int32(b, 4));
    const auto end = std::min(size + 8, b.size());
    TapeBlock t;
    if (tag_is(b, 0, "PZXT")) {
      continue;  // the header
    }
    if (tag_is(b, 0, "PULS")) {
      t.set_block_id(int32(b, 0));
      t.initial_level = false;
      bool level = !t.initial_level;
      while (pos < end) {
        int count = 1;
        int duration = word(b, pos);
        pos += 2;
        if (duration >= 0x8000) {  // a repeat count, then the duration
          count = duration & 0x7FFF;
          duration = word(b, pos);
          pos += 2;
        }
        if (duration >= 0x8000) {  // an extended (32-bit) duration
          duration = ((duration & 0x7FFF) << 16) | word(b, pos);
          pos += 2;
        }
        for (int i = 0; i < count; ++i) {
          level = !level;
          t.add_period(duration, level);
        }
      }
      t.type = TapeBlockType::PzxPulses;
      blocks.push_back(std::move(t));
    } else if (tag_is(b, 0, "DATA")) {
      t.set_block_id(int32(b, 0));
      std::vector<int> s0, s1;
      while (pos < end) {
        const auto raw_count = static_cast<std::uint32_t>(int32(b, pos));
        t.initial_level = (raw_count & 0x80000000u) != 0;
        bool level = !t.initial_level;
        const auto count = static_cast<std::size_t>(raw_count & 0x7FFFFFFF);
        pos += 4;
        const int tail = word(b, pos);
        pos += 2;
        const int p0 = byte(b, pos++);
        const int p1 = byte(b, pos++);
        for (int i = 0; i < p0; ++i, pos += 2) {
          s0.push_back(word(b, pos));
        }
        for (int i = 0; i < p1; ++i, pos += 2) {
          s1.push_back(word(b, pos));
        }
        t.data = bytes(b, pos, (count + 7) >> 3);
        pos += (count + 7) >> 3;
        std::size_t done = 0;
        for (const auto by : t.data) {
          for (int i = 7; i >= 0 && done < count; --i, ++done) {
            for (const int p : ((by >> i) & 1) != 0 ? s1 : s0) {
              level = !level;
              t.add_period(p, level);
            }
          }
        }
        if (tail > 0) {
          level = !level;
          t.add_period(tail, level);
        }
      }
      t.type = TapeBlockType::PzxData;
      blocks.push_back(std::move(t));
    } else if (tag_is(b, 0, "PAUS")) {
      t.set_block_id(int32(b, 0));
      const auto d = static_cast<std::uint32_t>(int32(b, pos));
      t.initial_level = (d & 0x80000000u) != 0;
      bool level = !t.initial_level;
      const int duration = static_cast<int>(d & 0x7FFFFFFF);
      t.type = TapeBlockType::PzxPause;
      level = !level;
      t.add_period(0, level);
      level = !level;
      t.add_period(duration, level);
      level = !level;
      t.add_period(0, level);
      blocks.push_back(std::move(t));
    } else if (tag_is(b, 0, "BRWS")) {
      t.set_block_id(int32(b, 0));
      t.type = TapeBlockType::PzxBrowse;
      t.add_info(TapeInfo::Comments, ascii(b, 8, std::min(size, b.size() - 8)));
      blocks.push_back(std::move(t));
    } else if (tag_is(b, 0, "STOP")) {
      t.set_block_id(int32(b, 0));
      if (word(b, pos) == 1) {
        t.type = TapeBlockType::StopTheTape48K;
        t.command = TapeCommand::StopTheTape48K;
      } else {
        t.type = TapeBlockType::PauseOrStop;
        t.command = TapeCommand::StopTheTape;
      }
      blocks.push_back(std::move(t));
    }
  }
  return blocks;
}

} // namespace vitrine::devices
