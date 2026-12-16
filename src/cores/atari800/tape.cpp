// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari800/tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::atari800 {

namespace {

constexpr double kTstates = 3'500'000.0;

std::uint16_t le16(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint16_t>(d[at] | (d[at + 1] << 8));
}

// A run of one level, merged with the last if it has the same level.
void run(devices::TapeBlock& b, double tstates, bool level) {
  const int t = std::max(1, static_cast<int>(tstates + 0.5));
  if (!b.levels.empty() && (b.levels.back() != 0) == level) {
    b.periods.back() += t;
  } else {
    b.add_period(t, level);
  }
}

// The deck takes a period's level at its start, except the first one played (it keeps the level it had, low): a
// moment of the first level ahead of it, so the leader is a mark from the start (the OS's baud measurement waits
// for the first space).
void lead_in(devices::TapeBlock& b) {
  if (b.levels.empty()) {
    return;
  }
  b.periods.insert(b.periods.begin(), 1);
  b.levels.insert(b.levels.begin(), b.levels.front());
}

}  // namespace

bool is_cas(std::span<const std::uint8_t> image) {
  return image.size() >= 8 && image[0] == 'F' && image[1] == 'U' && image[2] == 'J' && image[3] == 'I';
}

namespace {

void append_chunk(std::vector<std::uint8_t>& out, std::string_view id, std::span<const std::uint8_t> body,
                  std::uint16_t aux) {
  out.insert(out.end(), id.begin(), id.end());
  out.push_back(static_cast<std::uint8_t>(body.size() & 0xFF));
  out.push_back(static_cast<std::uint8_t>((body.size() >> 8) & 0xFF));
  out.push_back(static_cast<std::uint8_t>(aux & 0xFF));
  out.push_back(static_cast<std::uint8_t>((aux >> 8) & 0xFF));
  out.insert(out.end(), body.begin(), body.end());
}

} // namespace

std::vector<std::uint8_t> write_cas(std::uint16_t baud, std::span<const TapeRecordView> records) {
  std::vector<std::uint8_t> out;
  out.reserve(8 + 8 + static_cast<std::size_t>(records.size()) * 8);
  append_chunk(out, "FUJI", std::span<const std::uint8_t>{}, 0);
  append_chunk(out, "baud", std::span<const std::uint8_t>{}, baud);
  for (const TapeRecordView& record : records) {
    append_chunk(out, "data", record.bytes, record.gap_ms);
  }
  return out;
}

std::vector<std::uint8_t> blank_cas() {
  std::vector<std::uint8_t> out;
  append_chunk(out, "FUJI", std::span<const std::uint8_t>{}, 0);
  return out;
}

std::vector<devices::TapeBlock> tape_blocks(std::span<const std::uint8_t> image, const std::string& name,
                                            std::uint32_t /*cpu_hz*/) {
  std::vector<devices::TapeBlock> out;
  if (is_cas(image)) {
    int baud = 600;
    std::size_t at = 0;
    while (at + 8 <= image.size()) {
      const std::string id(reinterpret_cast<const char*>(image.data() + at), 4);
      const std::size_t len = le16(image, at + 4);
      const std::uint16_t aux = le16(image, at + 6);
      if (at + 8 + len > image.size()) {
        break;
      }
      const auto body = image.subspan(at + 8, len);
      if (id == "baud") {
        baud = aux != 0 ? aux : 600;
      } else if (id == "data") {
        devices::TapeBlock b;
        b.type = devices::TapeBlockType::PureData;
        b.data.assign(body.begin(), body.end());
        b.initial_level = true;
        // the gap before the record (the inter-record gap of steady mark tone), then the bytes
        run(b, aux * kTstates / 1000.0, true);
        const double bit = kTstates / baud;
        for (const auto byte : body) {
          run(b, bit, false);
          for (int i = 0; i < 8; ++i) {
            run(b, bit, ((byte >> i) & 1) != 0);
          }
          run(b, bit, true);
        }
        // (no pause after it: the deck's pauses are silence, a space to the 410, and the gap is the leading mark run)
        out.push_back(std::move(b));
      } else if (id == "fsk ") {
        // tone lengths in tenths of a millisecond, alternating from a 0 (space)
        devices::TapeBlock b;
        b.type = devices::TapeBlockType::DirectRecording;
        b.initial_level = true;
        run(b, aux * kTstates / 1000.0, true);
        bool level = false;
        for (std::size_t i = 0; i + 1 < body.size(); i += 2) {
          run(b, le16(body, i) * kTstates / 10000.0, level);
          level = !level;
        }
        out.push_back(std::move(b));
      }
      at += 8 + len;
    }
    if (out.empty()) {
      if (image.size() == 8) {
        return out; // a blank tape (the FUJI chunk alone), to record on
      }
      throw std::runtime_error(name + " has no records");
    }
    lead_in(out.front());
    return out;
  }
  if (devices::is_wav(image)) {
    // the recording's half-waves: a short one (the 5327 Hz mark tone) a 1, a long one (3995 Hz) a 0, and anything
    // much longer (silence) the mark the recorder gives with no tone
    const auto waves = devices::read_wav(image);
    devices::TapeBlock b;
    b.type = devices::TapeBlockType::WavRecording;
    b.initial_level = true;
    const double mark_half = kTstates / 5327.0 / 2.0, space_half = kTstates / 3995.0 / 2.0;
    const double threshold = (mark_half + space_half) / 2.0;
    for (const auto& w : waves) {
      for (const int p : w.periods) {
        const bool level = p < threshold || p > space_half * 3.0;
        run(b, p, level);
      }
    }
    if (b.periods.empty()) {
      throw std::runtime_error(name + " is an empty recording");
    }
    lead_in(b);
    out.push_back(std::move(b));
    return out;
  }
  throw std::runtime_error(name + " is not an Atari tape (CAS or WAV)");
}

std::vector<emu::TapeDeckStatus::Block> tape_block_details(const devices::TapeDeck& deck) {
  std::vector<emu::TapeDeckStatus::Block> out;
  const auto& blocks = deck.blocks();
  int program = -1;
  bool expect_start = true;
  for (std::size_t i = 0; i < blocks.size(); ++i) {
    const auto& b = blocks[i];
    emu::TapeDeckStatus::Block d;
    d.start_seconds = static_cast<double>(deck.block_start_tstates(static_cast<int>(i))) / kTstates;
    d.length_seconds = static_cast<double>(deck.block_start_tstates(static_cast<int>(i) + 1)) / kTstates - d.start_seconds;
    if (b.type == devices::TapeBlockType::PureData) {
      d.type = "Data record";
      // an OS record: $55 $55, a control byte ($FC full, $FA partial, $FE the end), 128 bytes, a checksum
      if (b.data.size() == 132 && b.data[0] == 0x55 && b.data[1] == 0x55) {
        const std::uint8_t control = b.data[2];
        d.title = control == 0xFE ? "End of file" : control == 0xFA ? "Last record" : "Record, 128 bytes";
        unsigned sum = 0;
        for (std::size_t k = 0; k < 131; ++k) {
          sum += b.data[k];
          if (sum > 0xFF) {
            sum = (sum & 0xFF) + 1;
          }
        }
        d.checksum_ok = sum == b.data[131];
        if (expect_start) {
          ++program;
          d.starts_program = true;
          d.program_name = "File " + std::to_string(program + 1);
        }
        expect_start = control == 0xFE;
      } else {
        d.title = "Data, " + std::to_string(b.data.size()) + " bytes";
        if (program < 0) {
          program = 0;
          d.starts_program = true;
        }
      }
      double gap = 0;  // (the leading mark: its periods up to the first start bit, the lead-in included)
      for (std::size_t k = 0; k < b.periods.size() && k < b.levels.size() && b.levels[k] != 0; ++k) {
        gap += b.periods[k];
      }
      const int gap_ms = static_cast<int>(gap * 1000.0 / kTstates + 0.5);
      d.fields.emplace_back("Gap", std::to_string(gap_ms) + " ms");  // (the leading mark run)
    } else {
      d.type = b.type == devices::TapeBlockType::WavRecording ? "Recording" : "FSK tones";
      d.title = d.type;
      if (program < 0) {
        program = 0;
        d.starts_program = true;
      }
    }
    if (program < 0) {
      program = 0;
    }
    d.program = program;
    out.push_back(std::move(d));
  }
  return out;
}

}  // namespace vitrine::cores::atari800
