// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2022 Ian Karlsson
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: buram @ 98c27a650b buram.c, under the MIT licence (licenses/buram-MIT.txt)

#include "devices/storage/memory_card/mega_cd/mega_cd_backup.h"

#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>

namespace vitrine::devices {
namespace {

using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;
using Packet = std::array<std::uint8_t, 64>; // as it is in the memory
using Row = std::array<std::uint8_t, 8>;     // six symbols and two that guard them

constexpr std::size_t kBlock = 64, kHalf = 32, kEntry = 16;
constexpr std::size_t kFirst = 1; // block 0 isn't used
constexpr std::string_view kFormat{"SEGA_CD_ROM\0\1\0\0\0RAM_CARTRIDGE___", 32};

// Reed-Solomon codes over 64 or 256 numbers, which put one wrong symbol in eight right.
class Code {
public:
  Code(unsigned bits, unsigned polynomial, const std::array<std::uint8_t, 12>& generator)
      : last_((1u << bits) - 1), generator_(generator) {
    unsigned power = 1;
    for (unsigned i = 0; i < last_; ++i) {
      log_[power] = i;
      power_[i] = static_cast<std::uint8_t>(power);
      power <<= 1;
      if (power > last_) {
        power = (power ^ polynomial) & last_;
      }
    }
  }
  void guard(Row& row) const {
    row[6] = row[7] = 0;
    for (unsigned i = 0; i < 6; ++i) {
      if (row[i] != 0) {
        row[6] ^= power_[(log_[row[i]] + generator_[i]) % last_];
        row[7] ^= power_[(log_[row[i]] + generator_[i + 6]) % last_];
      }
    }
  }
  // False if more than one symbol is wrong.
  [[nodiscard]] bool correct(Row& row) const {
    std::uint8_t error = 0, where = 0;
    for (unsigned i = 0; i < 8; ++i) {
      error ^= row[i];
      if (row[i] != 0) {
        where ^= power_[(log_[row[i]] + 7 - i) % last_];
      }
    }
    if (error == 0) {
      return where == 0;
    }
    const unsigned from_end = where == 0 ? 8 : (last_ + log_[where] - log_[error]) % last_;
    if (from_end >= 8) {
      return false;
    }
    row[7 - from_end] ^= error;
    return true;
  }

private:
  unsigned last_;
  std::array<std::uint8_t, 12> generator_;
  std::array<unsigned, 256> log_{};
  std::array<std::uint8_t, 256> power_{};
};

const Code& bytes_code() {
  static const Code kCode(8, 0x1D, {87, 166, 113, 75, 198, 25, 167, 114, 76, 199, 26, 1});
  return kCode;
}
const Code& sixes_code() {
  static const Code kCode(6, 0x03, {20, 58, 56, 18, 26, 6, 59, 57, 19, 27, 7, 1});
  return kCode;
}

// Where symbol `i` of a row of the inner code is: they lie aslant, and the last of the data where there is room.
std::size_t place(std::size_t row, std::size_t i) {
  constexpr std::array<std::uint8_t, 8> kSixth = {0x2D, 0x2E, 0x2F, 0x08, 0x11, 0x1A, 0x23, 0x2C};
  return i < 5 ? row + i * 9 : i == 5 ? kSixth[row] : 0x30 + (i - 6) * 8 + row;
}
Row sixes(const Packet& packet, std::size_t row) {
  Row out{};
  for (std::size_t i = 0; i < 8; ++i) {
    out[i] = packet[place(row, i)] >> 2;
  }
  return out;
}
void put_sixes(Packet& packet, std::size_t row, const Row& in) {
  for (std::size_t i = 0; i < 8; ++i) {
    auto& byte = packet[place(row, i)];
    byte = static_cast<std::uint8_t>(in[i] << 2 | (byte & 3));
  }
}
// A row of the outer code: each symbol is one bit of eight bytes, the highest first.
Row columns(const Packet& packet, std::size_t row) {
  Row out{};
  for (std::size_t i = 0; i < 8; ++i) {
    for (std::size_t bit = 0; bit < 8; ++bit) {
      out[bit] = static_cast<std::uint8_t>(out[bit] << 1 | (packet[row + i * 8] >> (7 - bit) & 1));
    }
  }
  return out;
}
void put_columns(Packet& packet, std::size_t row, const Row& in) {
  for (std::size_t i = 0; i < 8; ++i) {
    std::uint8_t byte = 0;
    for (std::size_t bit = 0; bit < 8; ++bit) {
      byte = static_cast<std::uint8_t>(byte << 1 | (in[bit] >> (7 - i) & 1));
    }
    packet[row + i * 8] = byte;
  }
}

std::uint16_t crc(View data) {
  unsigned sum = 0;
  for (const std::uint8_t byte : data) {
    sum ^= static_cast<unsigned>(byte) << 8;
    for (int bit = 0; bit < 8; ++bit) {
      sum = (sum << 1 ^ ((sum & 0x8000) != 0 ? 0x1021u : 0u)) & 0xFFFF;
    }
  }
  return static_cast<std::uint16_t>(sum);
}

// 32 bytes with their sum before them and its opposite after, as six bits of each of 48 bytes.
Packet guarded(View data) {
  std::array<std::uint8_t, 36> plain{};
  const std::uint16_t sum = crc(data);
  plain[0] = static_cast<std::uint8_t>(sum >> 8);
  plain[1] = static_cast<std::uint8_t>(sum);
  std::ranges::copy(data, plain.begin() + 2);
  plain[34] = static_cast<std::uint8_t>(~plain[0]);
  plain[35] = static_cast<std::uint8_t>(~plain[1]);
  Packet out{};
  for (std::size_t i = 0; i < 12; ++i) {
    const unsigned three =
        static_cast<unsigned>(plain[i * 3]) << 16 | static_cast<unsigned>(plain[i * 3 + 1]) << 8 | plain[i * 3 + 2];
    for (std::size_t part = 0; part < 4; ++part) {
      out[i * 4 + part] = static_cast<std::uint8_t>((three >> (18 - 6 * part) & 0x3F) << 2);
    }
  }
  for (std::size_t row = 0; row < 8; ++row) {
    Row symbols = sixes(out, row);
    sixes_code().guard(symbols);
    put_sixes(out, row, symbols);
  }
  for (std::size_t row = 0; row < 8; ++row) {
    Row symbols = columns(out, row);
    bytes_code().guard(symbols);
    put_columns(out, row, symbols);
  }
  return out;
}

struct Guarded {
  std::array<std::uint8_t, kHalf> data{};
  bool sound = false;
};
Guarded unguarded(View block) {
  Packet packet{};
  std::ranges::copy(block.first(kBlock), packet.begin());
  for (std::size_t row = 0; row < 8; ++row) { // the sum over all of it judges in the end
    Row symbols = columns(packet, row);
    (void)bytes_code().correct(symbols);
    put_columns(packet, row, symbols);
  }
  for (std::size_t row = 0; row < 8; ++row) {
    Row symbols = sixes(packet, row);
    (void)sixes_code().correct(symbols);
    put_sixes(packet, row, symbols);
  }
  std::array<std::uint8_t, 36> plain{};
  for (std::size_t i = 0; i < 12; ++i) {
    unsigned three = 0;
    for (std::size_t part = 0; part < 4; ++part) {
      three = three << 6 | packet[i * 4 + part] >> 2;
    }
    plain[i * 3] = static_cast<std::uint8_t>(three >> 16);
    plain[i * 3 + 1] = static_cast<std::uint8_t>(three >> 8);
    plain[i * 3 + 2] = static_cast<std::uint8_t>(three);
  }
  Guarded out;
  std::copy_n(plain.begin() + 2, kHalf, out.data.begin());
  const std::uint16_t sum = crc(out.data);
  out.sound = sum == (plain[0] << 8 | plain[1]) || sum == (~(plain[34] << 8 | plain[35]) & 0xFFFF);
  return out;
}

// A number that is there four times over, for one that is damaged.
std::optional<std::size_t> agreed(View four) {
  for (std::size_t i = 0; i < 2; ++i) {
    std::size_t same = 0;
    for (std::size_t j = 0; j < 4; ++j) {
      same += std::ranges::equal(four.subspan(i * 2, 2), four.subspan(j * 2, 2)) ? 1 : 0;
    }
    if (same >= 3) {
      return static_cast<std::size_t>(four[i * 2]) << 8 | four[i * 2 + 1];
    }
  }
  return std::nullopt;
}

std::size_t blocks_of(const MegaCdSave& save) {
  const std::size_t each = save.guarded ? kHalf : kBlock;
  return (save.data.size() + each - 1) / each;
}
std::size_t directory_blocks(std::size_t saves) { return (saves + 1) / 2; }

} // namespace

bool is_mega_cd_backup(View end) {
  return end.size() >= kBlock &&
         std::ranges::equal(end.last(kHalf).first(11), kFormat.substr(0, 11),
                            [](std::uint8_t a, char b) { return a == static_cast<std::uint8_t>(b); });
}

Bytes blank_mega_cd_backup(std::size_t size) {
  Bytes memory(size);
  const auto last = memory.end() - static_cast<std::ptrdiff_t>(kBlock);
  std::fill_n(last, 11, std::uint8_t{'_'});
  last[15] = kBlock;
  std::ranges::copy(kFormat, last + kHalf);
  return *mega_cd_backup_with(memory, {});
}

std::vector<MegaCdSave> mega_cd_saves(View memory) {
  std::vector<MegaCdSave> out;
  if (memory.size() < 4 * kBlock || !is_mega_cd_backup(memory)) {
    return out;
  }
  const std::size_t last = memory.size() - kBlock;
  const std::size_t count = std::min(agreed(memory.subspan(last + 0x18, 8)).value_or(0), last / kHalf - 2);
  for (std::size_t i = 0; i < count; ++i) { // from the end down, two in a block
    const std::size_t at = last - (i + 1) * kHalf;
    const Guarded block = unguarded(memory.subspan(at / kBlock * kBlock, kBlock));
    const auto entry = View(block.data).subspan(at % kBlock / 2, kEntry);
    MegaCdSave save;
    save.name.assign(entry.begin(), entry.begin() + kMegaCdNameLength);
    save.guarded = entry[11] != 0;
    const std::size_t start = static_cast<std::size_t>(entry[12]) << 8 | entry[13];
    const std::size_t blocks = static_cast<std::size_t>(entry[14]) << 8 | entry[15];
    if (!block.sound) {
      save.problem = "its entry in the directory is damaged";
    } else if (start < kFirst || (start + blocks) * kBlock > last) {
      save.problem = "its entry in the directory leads outside of the memory";
    } else if (!save.guarded) {
      const auto data = memory.subspan(start * kBlock, blocks * kBlock);
      save.data.assign(data.begin(), data.end());
    } else {
      for (std::size_t b = start; b < start + blocks; ++b) {
        const Guarded part = unguarded(memory.subspan(b * kBlock, kBlock));
        save.data.insert(save.data.end(), part.data.begin(), part.data.end());
        if (!part.sound) {
          save.problem = "a part of it is damaged beyond what its codes put right";
        }
      }
    }
    out.push_back(std::move(save));
  }
  return out;
}

std::size_t mega_cd_free_bytes(View memory) {
  if (!is_mega_cd_backup(memory)) {
    return 0;
  }
  const auto saves = mega_cd_saves(memory);
  std::size_t used = kFirst + 1 + directory_blocks(saves.size() + 1);
  for (const auto& save : saves) {
    used += blocks_of(save);
  }
  const std::size_t all = memory.size() / kBlock;
  return used < all ? (all - used) * kBlock : 0;
}

std::optional<Bytes> mega_cd_backup_with(View memory, std::span<const MegaCdSave> saves) {
  Bytes out(memory.size());
  const std::size_t last = memory.size() - kBlock;
  std::ranges::copy(memory.subspan(last), out.begin() + static_cast<std::ptrdiff_t>(last));
  const std::size_t room = last / kBlock - directory_blocks(saves.size());
  std::array<std::uint8_t, kHalf> pair{};
  std::size_t block = kFirst;
  for (std::size_t i = 0; i < saves.size(); ++i) {
    const MegaCdSave& save = saves[i];
    const std::size_t blocks = blocks_of(save);
    if (block + blocks > room || blocks > 0xFFFF) {
      return std::nullopt;
    }
    const std::size_t at = last - (i + 1) * kHalf;
    const auto entry = std::span(pair).subspan(at % kBlock / 2, kEntry);
    if (i % 2 == 0) {
      pair = {};
    }
    std::ranges::copy(mega_cd_name(save.name), entry.begin());
    entry[11] = save.guarded ? 0xFF : 0;
    entry[12] = static_cast<std::uint8_t>(block >> 8);
    entry[13] = static_cast<std::uint8_t>(block);
    entry[14] = static_cast<std::uint8_t>(blocks >> 8);
    entry[15] = static_cast<std::uint8_t>(blocks);
    std::ranges::copy(guarded(pair), out.begin() + static_cast<std::ptrdiff_t>(at / kBlock * kBlock));

    Bytes data = save.data;
    data.resize(blocks * (save.guarded ? kHalf : kBlock));
    for (std::size_t b = 0; b < blocks; ++b, ++block) {
      const auto to = out.begin() + static_cast<std::ptrdiff_t>(block * kBlock);
      if (save.guarded) {
        std::ranges::copy(guarded(View(data).subspan(b * kHalf, kHalf)), to);
      } else {
        std::ranges::copy(View(data).subspan(b * kBlock, kBlock), to);
      }
    }
  }
  // the free blocks, less one for the next save's entry unless there is half a block for it
  const std::size_t entry = saves.size() % 2 == 0 ? 1 : 0;
  const std::size_t free = room - block > entry ? room - block - entry : 0;
  for (std::size_t i = 0; i < 4; ++i) {
    std::uint8_t* const to = out.data() + last + 0x10 + i * 2;
    to[0] = static_cast<std::uint8_t>(free >> 8);
    to[1] = static_cast<std::uint8_t>(free);
    to[8] = static_cast<std::uint8_t>(saves.size() >> 8);
    to[9] = static_cast<std::uint8_t>(saves.size());
  }
  return out;
}

Bytes mega_cd_backup_of(View file, std::size_t size) {
  if (file.size() < kMegaCdMemory || file.size() % kMegaCdMemory != 0 || !is_mega_cd_backup(file)) {
    throw std::runtime_error("This is no Mega-CD's backup RAM that has been formatted.");
  }
  if (file.size() == size) {
    return {file.begin(), file.end()};
  }
  auto memory = mega_cd_backup_with(blank_mega_cd_backup(size), mega_cd_saves(file));
  if (!memory) {
    throw std::runtime_error(std::format("The saves in it don't all fit into {}K.", size / 1024));
  }
  return std::move(*memory);
}

std::string mega_cd_name(std::string_view name) {
  std::string out(kMegaCdNameLength, '_');
  for (std::size_t i = 0; i < std::min(name.size(), out.size()); ++i) {
    const char c = name[i];
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
      out[i] = c;
    } else if (c >= 'a' && c <= 'z') {
      out[i] = static_cast<char>(c - 32);
    }
  }
  return out;
}

} // namespace vitrine::devices
