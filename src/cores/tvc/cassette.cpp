// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/lib/formats/tvc_cas.cpp (the .cas header and sector layout and the tape's
//               FSK frequencies)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/tvc/cassette.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace vitrine::cores::tvc {

namespace {

constexpr int kBit0Freq = 1812;
constexpr int kBit1Freq = 2577;
// MAME uses 2128 Hz. The ROM measures the leader to set the threshold between its two data-bit
// durations; with this emulation's instruction and timer latencies that threshold lands one count
// too high for a first-in-byte zero bit, so the leader is generated a little faster than MAME's.
constexpr int kPreFreq = 2284;
constexpr int kSyncFreq = 1359;
constexpr std::size_t kHeaderBytes = 0x90;
constexpr double kTapeTstates = 3'500'000.0; // the tape formats' reference clock

std::uint16_t calculate_crc(const std::uint8_t* bytes, int size) {
  std::uint16_t crc = 0;
  for (int i = 0; i < size; ++i) {
    for (int b = 0; b < 8; ++b) {
      std::uint8_t al = (bytes[i] & (1 << b)) != 0 ? 0x80 : 0x00;
      al ^= static_cast<std::uint8_t>((crc >> 8) & 0xFF);
      if ((al & 0x80) != 0) {
        crc ^= 0x0810;
      }
      crc <<= 1;
      if ((al & 0x80) != 0) {
        crc += 1;
      }
    }
  }
  return crc;
}

// Writes the tape's signal to a block: `emit` is one half-period at `freq` Hz and `level` (0/1).
class Writer {
public:
  explicit Writer(devices::TapeBlock& b) : b_(b) {}
  void half(int freq, bool level) {
    const int period = static_cast<int>(std::lround(kTapeTstates / (2.0 * freq)));
    b_.periods.push_back(std::max(period, 1));
    b_.levels.push_back(level ? 1 : 0);
  }
  void cycle(int freq) {
    half(freq, true);
    half(freq, false);
  }
  void bytes(const std::uint8_t* data, int size) {
    while (size-- > 0) {
      const std::uint8_t byte = *data++;
      for (int i = 0; i < 8; ++i) {
        if (((byte >> i) & 0x01) != 0) {
          cycle(kBit1Freq);
        } else {
          cycle(kBit0Freq);
        }
      }
    }
  }
  void predata(int n) {
    for (int i = 0; i < n; ++i) {
      cycle(kPreFreq);
    }
  }
  void sync() {
    cycle(kSyncFreq);
    b_.initial_level = true;
  }
  void silence(int tenths_of_second) {
    // A run of the low level: no edges.
    const int tstates = static_cast<int>(kTapeTstates * tenths_of_second / 10.0);
    b_.periods.push_back(std::max(tstates, 1));
    b_.levels.push_back(0);
  }

private:
  devices::TapeBlock& b_;
};

} // namespace

std::vector<devices::TapeBlock> read_tvc_cas(std::span<const std::uint8_t> image) {
  if (image.size() < kHeaderBytes || image[0] != 0x11) {
    throw std::runtime_error("not a TVC .cas file (no 0x11 signature)");
  }
  const std::uint8_t* header = image.data();
  const int cas_size = static_cast<int>(header[0x82]) | (static_cast<int>(header[0x83]) << 8);

  std::vector<devices::TapeBlock> blocks;
  {
    // The header record and its leader and pilot.
    devices::TapeBlock b;
    b.type = devices::TapeBlockType::PureTone;
    b.add_info(devices::TapeInfo::Title, "TVC cassette header");
    Writer w(b);
    w.silence(20);
    w.predata(10240);
    w.sync();
    std::uint8_t buf[64];
    int n = 0;
    const auto add = [&](std::uint8_t v) { buf[n++] = v; };
    add(0x00);
    add(0x6A);
    add(0xFF); // head sector
    add(0x11); // not buffered
    add(0x00); // not write protected
    add(0x01); // 1 sector
    add(0x00); // sector number
    add(0x12); // head size
    add(0x01); // name size
    add(' ');  // name
    add(0x00);
    add(header[0x81]); // type
    add(header[0x82]); // size LSB
    add(header[0x83]); // size MSB
    add(header[0x84]); // autostart
    for (int i = 0; i < 10; ++i) {
      add(0x00);
    }
    add(0x00); // file version
    add(0x00); // no last sector
    const std::uint16_t crc = calculate_crc(buf, n);
    add(static_cast<std::uint8_t>(crc & 0xFF));
    add(static_cast<std::uint8_t>((crc >> 8) & 0xFF));
    w.bytes(buf, n);
    w.predata(5);
    w.silence(10);
    blocks.push_back(std::move(b));
  }

  {
    // The data record: its leader, the data header and one block per session.
    devices::TapeBlock b;
    b.type = devices::TapeBlockType::TurboSpeedData;
    b.add_info(devices::TapeInfo::Title, "TVC cassette data");
    b.add_info(devices::TapeInfo::DataBytes, std::to_string(cas_size));
    Writer w(b);
    w.predata(5120);
    w.sync();

    std::uint8_t tmp[512];
    int idx = 0;
    tmp[idx++] = 0x00;
    tmp[idx++] = 0x6A;
    tmp[idx++] = 0x00; // data sector
    tmp[idx++] = 0x11; // not buffered
    tmp[idx++] = 0x00; // not write protected
    const auto sector_count = static_cast<std::uint8_t>((cas_size / 256) + ((cas_size % 256) > 0 ? 1 : 0));
    tmp[idx++] = sector_count;
    std::uint8_t sector_number = 1;
    const int sector_num = cas_size / 256;
    for (int i = 0; i <= sector_num; ++i) {
      tmp[idx++] = sector_number++;
      if (i == sector_num) {
        tmp[idx++] = static_cast<std::uint8_t>(cas_size % 256);
      } else {
        tmp[idx++] = 0x00;
      }
      const int sector_size = i == sector_num ? (cas_size % 256) : 256;
      for (int k = 0; k < sector_size; ++k) {
        const std::size_t at = kHeaderBytes + static_cast<std::size_t>(i) * 256 + static_cast<std::size_t>(k);
        tmp[idx++] = at < image.size() ? image[at] : 0x00;
      }
      if (i == sector_num || ((i + 1) == sector_num && (cas_size % 256) == 0)) {
        tmp[idx++] = 0xFF; // last sector
      } else {
        tmp[idx++] = 0x00;
      }
      const std::uint16_t crc = calculate_crc(tmp, idx);
      tmp[idx++] = static_cast<std::uint8_t>(crc & 0xFF);
      tmp[idx++] = static_cast<std::uint8_t>((crc >> 8) & 0xFF);
      w.bytes(tmp, idx);
      idx = 0;
    }
    w.predata(5);
    w.silence(10);
    blocks.push_back(std::move(b));
  }
  return blocks;
}

} // namespace vitrine::cores::tvc
