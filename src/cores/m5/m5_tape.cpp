// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sord M5 .cas reader. The file is the monitor's own tape byte stream (a 16-byte "SORDM5" header, then the
// bytes the monitor's save routine wrote, block after block), so the signal is made the way the monitor's save
// routine makes it (its code at &163A, read from the monitor ROM): the loader measures the width of each HIGH
// pulse (the routine at &1739 times between two edges), a 1 bit is D wide and a 0 bit is 2D, and each byte is a
// start bit (0), its eight bits least significant first and a stop bit (1). A block starts at each &48 &1F (the
// monitor's header mark). See docs/m5.md.

#include "cores/m5/m5_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <array>
#include <charconv>
#include <map>
#include <string>

namespace vitrine::cores::m5 {

namespace {

constexpr std::array<std::uint8_t, 6> kMagic = {'S', 'O', 'R', 'D', 'M', '5'};
constexpr std::size_t kFileHeader = 16;  // "SORDM5", a zero and nine bytes more
constexpr int kFirstLeaderBits = 8192;   // a long run of 1s before the first record (the ROM waits for the motor)
constexpr int kRecordLeaderBits = 1024;  // and a shorter one before each later record

bool magic_at(std::span<const std::uint8_t> d) {
  if (d.size() < kFileHeader) {
    return false;
  }
  for (std::size_t i = 0; i < kMagic.size(); ++i) {
    if (d[i] != kMagic[i]) {
      return false;
    }
  }
  return d[kMagic.size()] == 0; // (what follows may say who made the file)
}

// A period at `half` T-states with the running fraction carried, so a long run keeps its exact rate.
struct Emitter {
  devices::TapeBlock& b;
  double carry = 0.0;
  bool level = false;
  void half(double t) {
    carry += t;
    const int whole = static_cast<int>(carry);
    carry -= whole;
    b.periods.push_back(whole);
    b.levels.push_back(level ? 1 : 0);
    level = !level;
  }
  void bit(bool one) {
    const double d = one ? half_one : half_one * 2.0;
    half(d);
    half(d);
  }
  void byte(std::uint8_t v) {
    bit(false);  // start bit
    for (int i = 0; i < 8; ++i) {
      bit(((v >> i) & 1) != 0);
    }
    bit(true);  // stop bit
  }
  double half_one;
};

std::string block_name(std::span<const std::uint8_t> block) {
  if (block.size() < 13) {
    return {};
  }
  std::string name;
  for (std::size_t i = 3; i < 13; ++i) {
    const char c = static_cast<char>(block[i]);
    if (c == 0) {
      break;
    }
    name.push_back(c);
  }
  while (!name.empty() && (name.back() == ' ' || name.back() == 0)) {
    name.pop_back();
  }
  while (!name.empty() && name.front() == ' ') {
    name.erase(name.begin());
  }
  return name;
}

} // namespace

bool is_m5_cas(std::span<const std::uint8_t> data) { return magic_at(data); }

std::vector<devices::TapeBlock> read_m5_cas(std::span<const std::uint8_t> data, double half_one_tstates) {
  if (!is_m5_cas(data)) {
    throw devices::TapeFormatError("Not a Sord M5 CAS file: it doesn't start with \"SORDM5\"");
  }
  // Block starts: each header record (&48 &1F), found by going from record to record.
  std::vector<std::size_t> starts;
  for (std::size_t i = kFileHeader; i + 1 < data.size();) {
    if (data[i] == 0x48 && data[i + 1] == 0x1F) {
      starts.push_back(i);
      i += 2 + 31 + 1;
    } else if (data[i] == 0x44) {
      i += 2 + (data[i + 1] == 0 ? std::size_t{256} : data[i + 1]) + 1;
    } else {
      ++i;
    }
  }
  if (starts.empty()) {
    starts.push_back(kFileHeader);
  }
  std::vector<devices::TapeBlock> out;
  for (std::size_t s = 0; s < starts.size(); ++s) {
    const auto begin = starts[s];
    const auto end = s + 1 < starts.size() ? starts[s + 1] : data.size();
    const auto block = data.subspan(begin, end - begin);
    devices::TapeBlock b;
    b.type = devices::TapeBlockType::CasData;
    b.data.assign(block.begin(), block.end());
    b.initial_level = false;
    Emitter e{b, 0.0, false, half_one_tstates};
    // The file is a run of records, each with its own leader: a header ([0x48][31][31 bytes][sum]) and then
    // data records ([0x44][length, 0 = 256][length bytes][sum]). The monitor re-synchronises on a leader before
    // each, so a leader goes before every record.
    const auto leader = [&](int bits) {
      for (int k = 0; k < bits * 2; ++k) {
        e.half(half_one_tstates); // a square wave at the 1 bit's rate
      }
    };
    // the first (header) record: the length byte at [1]
    std::size_t i = 0;
    std::size_t first_end = block.size() >= 2 ? std::min(block.size(), std::size_t{2} + block[1] + 1) : block.size();
    if (block.size() >= 2 && block[0] == 0x48) {
      leader(kFirstLeaderBits);
      for (; i < first_end; ++i) {
        e.byte(block[i]);
      }
    }
    // then the data records
    while (i < block.size()) {
      leader(kRecordLeaderBits);
      std::size_t size = block.size() - i;
      if (block[i] == 0x44 && i + 2 <= block.size()) {
        const std::size_t len = block[i + 1] == 0 ? 256 : block[i + 1];
        if (i + 2 + len + 1 <= block.size()) {
          size = 2 + len + 1;
        }
      }
      for (std::size_t k = 0; k < size; ++k) {
        e.byte(block[i + k]);
      }
      i += size;
    }
    const auto name = block_name(block);
    b.add_info(devices::TapeInfo::Title,
               name.empty() ? "Data, " + std::to_string(block.size()) + " bytes"
                            : "\"" + name + "\", " + std::to_string(block.size()) + " bytes");
    out.push_back(std::move(b));
  }
  return out;
}

std::optional<std::vector<std::uint8_t>> join_m5_cas(std::span<const emu::NamedFile> files) {
  std::map<int, std::span<const std::uint8_t>> by_number;
  for (const auto& file : files) {
    if (file.name.ends_with('/')) {
      continue; // a folder of the archive
    }
    const auto slash = file.name.find_last_of("/\\");
    const std::string name = slash == std::string::npos ? file.name : file.name.substr(slash + 1);
    int number = 0;
    const auto [end, error] = std::from_chars(name.data(), name.data() + name.size(), number);
    if (error != std::errc{} || end == name.data() + name.size() || *end != '_' || !is_m5_cas(file.data) ||
        !by_number.emplace(number, file.data).second) {
      return std::nullopt;
    }
  }
  if (by_number.size() < 2) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> joined(by_number.begin()->second.begin(), by_number.begin()->second.begin() + kFileHeader);
  for (const auto& [number, data] : by_number) {
    joined.insert(joined.end(), data.begin() + kFileHeader, data.end());
  }
  return joined;
}

} // namespace vitrine::cores::m5
