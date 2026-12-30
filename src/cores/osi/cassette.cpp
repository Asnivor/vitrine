// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/osi/osi.cpp (the 4800 Hz Kansas City modulator and the 40 kHz tone sampler)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/osi/cassette.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace vitrine::cores::osi {

namespace {

using devices::TapeBlock;
using devices::TapeBlockType;
using devices::TapeInfo;

// The KCS tone in tape T-states (3.5 MHz). A 2400 Hz half-cycle is 3,500,000 / 4800 = 4375/6
// T-states, so the whole waveform is timed in units of that fraction: a 300-baud bit is 16 units
// (16 half-cycles of mark, or 8 of space), and every edge lands on an exact T-state.
constexpr std::int64_t kUnitNum = 4375;
constexpr std::int64_t kUnitDen = 6;
constexpr std::int64_t kTstatesPerSecond = 3'500'000;
constexpr std::int64_t kBitUnits = 16;
constexpr std::int64_t kBitCellsPerSecond = 300;
constexpr int kLeaderHalves = 1200; // a quarter second of mark tone before the first start bit
constexpr int kTrailerHalves = 800;
constexpr int kMarkLimitTstates = 1100; // between the 729 T mark and 1458 T space half-cycles

std::vector<std::uint8_t> to_bytes(const std::string& text) { return {text.begin(), text.end()}; }

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
  out.push_back(static_cast<std::uint8_t>(value & 0xFF));
  out.push_back(static_cast<std::uint8_t>(value >> 8));
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  out.push_back(static_cast<std::uint8_t>(value & 0xFF));
  out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
  out.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
  out.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
}

struct SignalRun {
  std::int64_t start = 0;
  std::int64_t end = 0;
  std::int64_t tstates = 0;
  bool mark = false;
  bool level = false;
};

std::vector<SignalRun> signal_runs(const std::vector<TapeBlock>& blocks) {
  std::vector<SignalRun> runs;
  std::int64_t time = 0;
  for (const auto& run : devices::tape_signal(blocks)) {
    SignalRun r;
    r.start = time;
    r.tstates = run.tstates;
    r.end = time + run.tstates;
    r.mark = run.tstates < kMarkLimitTstates;
    r.level = run.level;
    runs.push_back(r);
    time = r.end;
  }
  return runs;
}

} // namespace

void Cassette::master_reset() {
  tx_busy_ = false;
  txd_ = true;
  tx_ticks_ = 0;
  rx_idle_ = true;
  rx_bit_ = 0;
  rx_ticks_ = 0;
  prev_rxd_ = rxd_;
}

void Cassette::reset() {
  tx_frame_ = 0;
  tx_bit_ = 0;
  tx_ticks_ = 0;
  tx_busy_ = false;
  txd_ = true;
  cass_phase_ = 0;
  cass_old_ = true;
  output_ = false;
  sample_ticks_ = 0;
  ear_prev_ = false;
  rxd_ = true;
  prev_rxd_ = true;
  rx_idle_ = true;
  rx_bit_ = 0;
  rx_ticks_ = 0;
}

int Cassette::bit_ticks(const devices::Mc6850& acia) {
  switch (acia.control() & 0x03) {
  case 1:
    return 16; // /16: 4800 Hz / 16 = 300 baud
  case 2:
    return 64; // /64
  default:
    return 1; // /1
  }
}

void Cassette::deliver(devices::Mc6850& acia, bool bit) {
  if ((acia.control() & 0x03) == 2) {
    // the shared 6850 skips three of four bits at /64, as the BBC's 300-baud tape needs: give it four
    for (int i = 0; i < 4; ++i) {
      acia.receive_bit(bit);
    }
  } else {
    acia.receive_bit(bit);
  }
}

void Cassette::tick_4800(std::int64_t cpu_cycle, devices::Mc6850& acia, devices::TapeDeck& deck) {
  const int ticks = bit_ticks(acia);
  if (tx_busy_) {
    if (--tx_ticks_ <= 0) {
      ++tx_bit_;
      if (tx_bit_ < 10) {
        txd_ = ((tx_frame_ >> tx_bit_) & 1U) != 0;
        tx_ticks_ = ticks;
      } else {
        tx_busy_ = false;
        txd_ = true;
      }
    }
  }
  if (!tx_busy_ && acia.transmit_ready()) {
    const std::uint8_t value = acia.transmit();
    tx_frame_ = static_cast<std::uint16_t>((1U << 9) | (static_cast<unsigned>(value) << 1));
    tx_bit_ = 0;
    txd_ = false;
    tx_ticks_ = ticks;
    tx_busy_ = true;
  }

  // The receiver's 16x clock: a start edge starts a bit at the middle of the start bit, then one
  // sample every 16 clocks (or divider) through the eight data bits and the stop bit.
  if (rx_idle_) {
    if (prev_rxd_ && !rxd_) {
      rx_idle_ = false;
      rx_bit_ = 0;
      rx_ticks_ = std::max(1, ticks / 2);
    }
  } else if (--rx_ticks_ <= 0) {
    deliver(acia, rxd_);
    ++rx_bit_;
    if (rx_bit_ >= 10) {
      rx_idle_ = true;
      rx_ticks_ = 0;
    } else {
      rx_ticks_ = ticks;
    }
  }
  prev_rxd_ = rxd_;

  // MAME's kansas_w: phase since the transmitted bit changed; a 1 toggles the output every tick
  // (2400 Hz), a 0 every two ticks (1200 Hz).
  ++cass_phase_;
  if (txd_ != cass_old_) {
    cass_phase_ = 0;
    cass_old_ = txd_;
  }
  const bool level = txd_ ? ((cass_phase_ & 1) == 0) : ((cass_phase_ & 2) == 0);
  if (level != output_) {
    output_ = level;
    if (deck.recording()) {
      deck.record_level(level, cpu_cycle);
    }
  }
}

void Cassette::tick_40000(std::int64_t cpu_cycle, devices::TapeDeck& deck) {
  if (!deck.playing()) {
    sample_ticks_ = 0;
    ear_prev_ = false;
    rxd_ = true;
    prev_rxd_ = true;
    rx_idle_ = true;
    return;
  }
  if (sample_ticks_ < 0x40000000) {
    ++sample_ticks_;
  }
  const bool ear = deck.ear_bit(cpu_cycle);
  if (ear != ear_prev_) {
    ear_prev_ = ear;
    rxd_ = sample_ticks_ < 12; // 2400 Hz half-period ~8.3 samples; 1200 Hz ~16.7
    sample_ticks_ = 0;
  }
}

void Cassette::tape_transport(bool playing, bool level) {
  sample_ticks_ = 0;
  ear_prev_ = playing && level;
  rxd_ = true;
  prev_rxd_ = true;
  rx_idle_ = true;
  rx_bit_ = 0;
  rx_ticks_ = 0;
}

void Cassette::sync_state(emu::StateArchive& archive) {
  archive.section("Cassette", 1, [&] {
    archive.sync("tx_frame", tx_frame_);
    archive.sync("tx_bit", tx_bit_);
    archive.sync("tx_ticks", tx_ticks_);
    archive.sync("tx_busy", tx_busy_);
    archive.sync("txd", txd_);
    archive.sync("cass_phase", cass_phase_);
    archive.sync("cass_old", cass_old_);
    archive.sync("output", output_);
    archive.sync("sample_ticks", sample_ticks_);
    archive.sync("ear_prev", ear_prev_);
    archive.sync("rxd", rxd_);
    archive.sync("prev_rxd", prev_rxd_);
    archive.sync("rx_idle", rx_idle_);
    archive.sync("rx_bit", rx_bit_);
    archive.sync("rx_ticks", rx_ticks_);
  });
}

std::vector<TapeBlock> read_lod(std::span<const std::uint8_t> image, std::string_view title) {
  TapeBlock block;
  block.type = TapeBlockType::StandardSpeedData;
  block.set_block_id(static_cast<int>(TapeBlockType::StandardSpeedData));
  block.add_info(TapeInfo::Title, std::string(title));
  block.add_info(TapeInfo::DataLength, std::to_string(image.size()));
  block.data.assign(image.begin(), image.end());

  bool level = false;
  std::int64_t units = 0;
  std::int64_t last_tstates = 0;
  const auto half = [&](std::int64_t half_units) {
    units += half_units;
    const std::int64_t tstates = units * kUnitNum / kUnitDen;
    const int period = static_cast<int>(std::max<std::int64_t>(1, tstates - last_tstates));
    block.add_period(period, level);
    last_tstates = tstates;
    level = !level;
  };
  const auto tone = [&](bool one) {
    const int halves = one ? 16 : 8;
    const std::int64_t half_units = one ? 1 : 2;
    for (int i = 0; i < halves; ++i) {
      half(half_units);
    }
  };
  const auto byte = [&](std::uint8_t value) {
    tone(false); // start bit
    for (int bit = 0; bit < 8; ++bit) {
      tone(((value >> bit) & 1U) != 0);
    }
    tone(true); // one stop bit
  };

  for (int i = 0; i < kLeaderHalves; ++i) {
    half(1);
  }
  for (const std::uint8_t value : image) {
    byte(value);
  }
  for (int i = 0; i < kTrailerHalves; ++i) {
    half(1);
  }
  static_cast<void>(kBitUnits);
  std::vector<TapeBlock> blocks;
  blocks.push_back(std::move(block));
  return blocks;
}

std::vector<std::uint8_t> decode_lod(const std::vector<TapeBlock>& blocks) {
  const auto runs = signal_runs(blocks);
  if (runs.empty()) {
    return {};
  }
  const std::int64_t cell3 = 35'000; // one 300-baud bit in 1/3 T-state units (35000/3 T-states)
  std::vector<std::uint8_t> out;
  std::size_t search = 0;
  std::int64_t earliest3 = 0;
  for (;;) {
    // Find the next mark-to-space edge: the first half-cycle of a start bit.
    std::size_t start_run = runs.size();
    for (std::size_t i = search; i < runs.size(); ++i) {
      if (runs[i].start * 3 < earliest3) {
        continue;
      }
      if (!runs[i].mark && i > 0 && runs[i - 1].mark) {
        start_run = i;
        break;
      }
    }
    if (start_run == runs.size()) {
      break;
    }
    const std::int64_t start3 = runs[start_run].start * 3;
    auto sample = [&](int bit_index, std::size_t& cursor) {
      const std::int64_t t3 = start3 + static_cast<std::int64_t>(2 * bit_index + 1) * 17500;
      while (cursor + 1 < runs.size() && runs[cursor].end * 3 <= t3) {
        ++cursor;
      }
      return runs[cursor].mark;
    };
    std::size_t cursor = start_run;
    const bool start_bit = sample(0, cursor);
    std::uint8_t value = 0;
    for (int bit = 0; bit < 8; ++bit) {
      if (sample(bit + 1, cursor)) {
        value = static_cast<std::uint8_t>(value | (1U << bit));
      }
    }
    const bool stop_bit = sample(9, cursor);
    earliest3 = start3 + 10 * cell3 - 150; // allow a few T-states of recorded rounding
    search = start_run;
    if (!start_bit && stop_bit) {
      out.push_back(value);
    }
  }
  return out;
}

std::vector<std::uint8_t> write_wav(const std::vector<TapeBlock>& blocks) {
  constexpr int kSampleRate = 44100;
  constexpr std::int16_t kAmplitude = 16000;
  const auto runs = signal_runs(blocks);
  const std::int64_t total_tstates = runs.empty() ? 0 : runs.back().end;
  constexpr std::size_t kLeadSamples = 441; // 10 ms of silence so a WAV reader's DC tracker starts at rest
  const auto samples = kLeadSamples + static_cast<std::size_t>(total_tstates * kSampleRate / kTstatesPerSecond);
  std::vector<std::uint8_t> out;
  out.reserve(44 + samples * 2);
  const auto append = [&](const char* text) { out.insert(out.end(), text, text + 4); };
  append("RIFF");
  append_u32(out, static_cast<std::uint32_t>(36 + samples * 2));
  append("WAVE");
  append("fmt ");
  append_u32(out, 16);
  append_u16(out, 1); // PCM
  append_u16(out, 1); // mono
  append_u32(out, kSampleRate);
  append_u32(out, kSampleRate * 2);
  append_u16(out, 2);
  append_u16(out, 16);
  append("data");
  append_u32(out, static_cast<std::uint32_t>(samples * 2));
  std::size_t run = 0;
  for (std::size_t i = 0; i < samples; ++i) {
    if (i < kLeadSamples) {
      append_u16(out, 0);
      continue;
    }
    const auto j = i - kLeadSamples;
    const std::int64_t t = static_cast<std::int64_t>(j) * kTstatesPerSecond / kSampleRate;
    while (run + 1 < runs.size() && runs[run].end <= t) {
      ++run;
    }
    const std::int16_t sample =
        (run < runs.size() && runs[run].level) ? kAmplitude : static_cast<std::int16_t>(-kAmplitude);
    append_u16(out, static_cast<std::uint16_t>(sample));
  }
  return out;
}

std::vector<std::uint8_t> write_lod(const std::vector<TapeBlock>& blocks) { return decode_lod(blocks); }

} // namespace vitrine::cores::osi
