// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/c64tap/cbm_tape.h"

namespace vitrine::devices::cbm_tape {

namespace {

constexpr int kHeaderLeader = 0x6A00, kDataLeader = 0x1A00, kRepeatGap = 79, kTrailer = 78;

void put_byte(std::vector<std::uint32_t>& p, std::uint8_t b) {
  p.push_back(kLong);
  p.push_back(kMedium);
  int ones = 0;
  for (int bit = 0; bit < 8; ++bit) {
    const bool one = ((b >> bit) & 1) != 0;
    ones += one ? 1 : 0;
    p.push_back(one ? kMedium : kShort);
    p.push_back(one ? kShort : kMedium);
  }
  const bool check = (ones & 1) == 0;  // the nine bits odd
  p.push_back(check ? kMedium : kShort);
  p.push_back(check ? kShort : kMedium);
}

// One record, both copies: its leader, the countdowns, the payload and checksum, the end markers.
void put_record(std::vector<std::uint32_t>& p, std::span<const std::uint8_t> payload, int leader) {
  p.insert(p.end(), static_cast<std::size_t>(leader), kShort);
  for (int copy = 0; copy < 2; ++copy) {
    if (copy == 1) {
      p.insert(p.end(), kRepeatGap, kShort);
    }
    for (int c = 9; c >= 1; --c) {
      put_byte(p, static_cast<std::uint8_t>(copy == 0 ? 0x80 + c : c));
    }
    std::uint8_t sum = 0;
    for (const auto b : payload) {
      put_byte(p, b);
      sum ^= b;
    }
    put_byte(p, sum);
    p.push_back(kLong);
    p.push_back(kShort);
  }
  p.insert(p.end(), kTrailer, kShort);
}

} // namespace

std::vector<std::uint32_t> encode_file(std::string_view petscii_name, FileType type, std::uint16_t start,
                                       std::span<const std::uint8_t> data, std::uint32_t gap_cycles) {
  std::vector<std::uint8_t> hdr(192, 0x20);
  const auto end = static_cast<std::uint16_t>(start + data.size());
  hdr[0] = static_cast<std::uint8_t>(type);
  hdr[1] = static_cast<std::uint8_t>(start & 0xFF);
  hdr[2] = static_cast<std::uint8_t>(start >> 8);
  hdr[3] = static_cast<std::uint8_t>(end & 0xFF);
  hdr[4] = static_cast<std::uint8_t>(end >> 8);
  for (std::size_t i = 0; i < 16 && i < petscii_name.size(); ++i) {
    hdr[5 + i] = static_cast<std::uint8_t>(petscii_name[i]);
  }
  std::vector<std::uint32_t> p;
  p.reserve(static_cast<std::size_t>(kHeaderLeader + kDataLeader) + (data.size() + 220) * 2 * 20 + 400);
  put_record(p, hdr, kHeaderLeader);
  p.push_back(gap_cycles);
  put_record(p, data, kDataLeader);
  return p;
}

std::vector<Record> decode(std::span<const std::uint32_t> pulses, double speed) {
  const auto s_m = static_cast<std::uint32_t>((kShort + kMedium) / 2 * speed);
  const auto m_l = static_cast<std::uint32_t>((kMedium + kLong) / 2 * speed);
  const auto kind = [&](std::size_t i) -> int {  // 0 short, 1 medium, 2 long, 3 longer (a gap)
    const auto v = pulses[i];
    return v < s_m ? 0 : v < m_l ? 1 : v < static_cast<std::uint32_t>(kLong * 1.5 * speed) ? 2 : 3;
  };
  std::vector<Record> out;
  std::size_t i = 0;
  const std::size_t n = pulses.size();
  while (i + 20 <= n) {
    // a byte marker, then bytes until the end marker
    if (!(kind(i) == 2 && kind(i + 1) == 1)) {
      ++i;
      continue;
    }
    Record r;
    r.first_pulse = i;
    std::vector<std::uint8_t> bytes;
    bool ok = true;
    while (i + 20 <= n && kind(i) == 2 && kind(i + 1) == 1) {
      std::uint8_t b = 0;
      int ones = 0;
      for (int bit = 0; bit < 9 && ok; ++bit) {
        const int a = kind(i + 2 + bit * 2), c = kind(i + 3 + bit * 2);
        int v;
        if (a == 0 && c == 1) {
          v = 0;
        } else if (a == 1 && c == 0) {
          v = 1;
        } else {
          ok = false;
          break;
        }
        ones += v;
        if (bit < 8) {
          b = static_cast<std::uint8_t>(b | (v << bit));
        }
      }
      if (!ok || (ones & 1) == 0) {
        ok = false;
        break;
      }
      bytes.push_back(b);
      i += 20;
    }
    // a record: its countdown, then the payload and its checksum
    if (bytes.size() >= 10 && (bytes[0] == 0x89 || bytes[0] == 0x09)) {
      const std::uint8_t base = bytes[0] & 0x80;
      bool countdown = true;
      for (int c = 0; c < 9; ++c) {
        countdown = countdown && bytes[static_cast<std::size_t>(c)] == base + 9 - c;
      }
      if (countdown) {
        r.repeat = base == 0;
        r.payload.assign(bytes.begin() + 9, bytes.end() - 1);
        std::uint8_t sum = 0;
        for (const auto b : r.payload) {
          sum ^= b;
        }
        r.checksum_ok = sum == bytes.back();
        out.push_back(std::move(r));
      }
    }
    if (!ok) {
      ++i;
    }
  }
  return out;
}

std::optional<Header> header(std::span<const std::uint8_t> payload) {
  if (payload.size() != 192 || payload[0] < 1 || payload[0] > 5) {
    return std::nullopt;
  }
  Header h;
  h.type = static_cast<FileType>(payload[0]);
  h.start = static_cast<std::uint16_t>(payload[1] | payload[2] << 8);
  h.end = static_cast<std::uint16_t>(payload[3] | payload[4] << 8);
  for (int k = 0; k < 16; ++k) {
    const auto c = payload[static_cast<std::size_t>(5 + k)];
    h.name += c >= 0x20 && c < 0x60 ? static_cast<char>(c) : c >= 0xC1 && c <= 0xDA ? static_cast<char>(c - 0x80) : '?';
  }
  while (!h.name.empty() && h.name.back() == ' ') {
    h.name.pop_back();
  }
  return h;
}

} // namespace vitrine::devices::cbm_tape
