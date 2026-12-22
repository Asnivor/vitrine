// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

// The computer's side of a Commodore disk drive, for the drives' own tests (src/devices/storage/drives/cbm15*/tests):
// - IecHost: the serial (IEC) bus driven by hand at the C64 KERNAL's pace (its LISTEN, TALK, CIOUT, ACPTR, UNLISTEN
//   and UNTALK: the bit timing, the 200 us EOI wait and its acknowledge, the TALK turnaround), with the drive ticked a
//   microsecond at a time between the steps;
// - the DOS's operations on top of any host with those primitives (the 1551's TCBM host has them too): OPEN, a
//   channel read to EOI, a channel write, CLOSE, the error channel, LOAD, SAVE and a block read (U1);
// - a D64 made here, every sector's contents known;
// - the drives' ROMs from tests/data/local/firmware (Commodore's, local only).

#include "devices/storage/drives/cbm1541/cbm1541.h"
#include "devices/storage/floppy/media/gcr_disk.h"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::test {

inline std::filesystem::path cbm_firmware(const char* machine) {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / machine;
}

// A file's bytes, or nothing if it isn't there.
inline std::vector<std::uint8_t> read_rom(const std::filesystem::path& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) {
    return {};
  }
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

// The KERNAL's status byte (ST) bits.
constexpr std::uint8_t kStatusWriteTimeout = 0x01;
constexpr std::uint8_t kStatusReadTimeout = 0x02;
constexpr std::uint8_t kStatusEoi = 0x40;
constexpr std::uint8_t kStatusNotPresent = 0x80;

// The serial bus with the computer as the KERNAL drives it. `Drive` has set_bus(IecLines), tick(), pulls_clk() and
// pulls_data(); `ticks_per_us` is its clock in MHz (the 1541's 1, the 1571's and 1581's 2).
template <class Drive>
class IecHost {
public:
  IecHost(Drive& drive, int device, int ticks_per_us) : drive_(drive), device_(device), ticks_per_us_(ticks_per_us) {}

  // The computer's pulls (true: the line held low).
  bool atn = false, clk = false, data = false;
  std::uint8_t status = 0;
  std::uint64_t elapsed_us = 0;

  void wait(int us) {
    for (int i = 0; i < us; ++i) {
      drive_.set_bus({atn, clk, data});
      for (int t = 0; t < ticks_per_us_; ++t) {
        drive_.tick();
      }
      ++elapsed_us;
    }
  }
  [[nodiscard]] bool clk_line() {
    drive_.set_bus({atn, clk, data});
    return clk || drive_.pulls_clk();
  }
  [[nodiscard]] bool data_line() {
    drive_.set_bus({atn, clk, data});
    return data || drive_.pulls_data();
  }
  // Waits until a line is `pulled` (or not), polling each microsecond; false after `limit` us.
  bool until_clk(bool pulled, int limit) {
    for (int i = 0; i < limit; ++i) {
      if (clk_line() == pulled) {
        return true;
      }
      wait(1);
    }
    return clk_line() == pulled;
  }
  bool until_data(bool pulled, int limit) {
    for (int i = 0; i < limit; ++i) {
      if (data_line() == pulled) {
        return true;
      }
      wait(1);
    }
    return data_line() == pulled;
  }

  // One byte as the KERNAL's ISOUR sends it (the last of a stream with EOI); false if no listener takes it.
  bool send(std::uint8_t value, bool eoi) {
    if (!data_line()) {
      status |= kStatusNotPresent; // no listener holds DATA
      return false;
    }
    clk = false; // ready to send
    if (!until_data(false, 2'000'000)) {
      return false; // the listener never got ready
    }
    if (eoi) {
      // the listener notices CLK not pulled within 200 us and answers with a pulse on DATA
      if (!until_data(true, 1000) || !until_data(false, 1000)) {
        status |= kStatusWriteTimeout;
        return false;
      }
    }
    clk = true;
    wait(40);
    // each bit set up for 70 us with CLK held, then valid for 20 us with CLK let go (the typical Ts and Tv of the
    // Programmer's Reference Guide: the 1541's DOS needs about 60 us to see CLK pulled again after each bit)
    for (int b = 0; b < 8; ++b) {
      data = ((value >> b) & 1) == 0; // a 1 is the line released
      wait(70);
      clk = false; // the bit is valid
      wait(20);
      clk = true;
    }
    wait(20);
    data = false;
    // the listener takes the byte by pulling DATA within a millisecond
    if (!until_data(true, 1000)) {
      status |= kStatusWriteTimeout;
      return false;
    }
    return true;
  }

  // One byte as the KERNAL's ACPTR takes it; EOI sets kStatusEoi. Nothing on a timeout.
  std::optional<std::uint8_t> receive() {
    if (!until_clk(false, 3'000'000)) { // the talker ready to send
      status |= kStatusReadTimeout;
      return std::nullopt;
    }
    data = false; // ready for data
    if (!until_clk(true, 256)) {
      // no CLK within 256 us: EOI, acknowledged with DATA pulled for 60 us
      status |= kStatusEoi;
      data = true;
      wait(60);
      data = false;
      if (!until_clk(true, 256)) {
        status |= kStatusReadTimeout;
        return std::nullopt;
      }
    }
    std::uint8_t value = 0;
    for (int b = 0; b < 8; ++b) {
      if (!until_clk(false, 1000)) {
        status |= kStatusReadTimeout;
        return std::nullopt;
      }
      if (!data_line()) {
        value = static_cast<std::uint8_t>(value | (1 << b));
      }
      if (b < 7 && !until_clk(true, 1000)) {
        status |= kStatusReadTimeout;
        return std::nullopt;
      }
    }
    until_clk(true, 1000);
    data = true; // the byte taken
    if ((status & kStatusEoi) != 0) {
      wait(60); // the last: after a moment both lines let go (the KERNAL's DLADLH)
      clk = false;
      data = false;
    }
    return value;
  }

  // ATN with the command bytes (LISTEN or TALK and the secondary address).
  bool attention(std::uint8_t command, std::uint8_t secondary) {
    atn = true;
    clk = true;
    data = false;
    wait(1000);
    return send(command, false) && send(secondary, false);
  }
  // LISTEN and SECOND: the drive listens, the computer keeps CLK as the talker.
  bool listen(std::uint8_t secondary) {
    status = 0;
    const bool ok = attention(static_cast<std::uint8_t>(0x20 | device_), secondary);
    atn = false;
    wait(20);
    return ok;
  }
  // TALK and TKSA, then the turnaround: the computer holds DATA and lets CLK go; the drive takes CLK.
  bool talk(std::uint8_t secondary) {
    status = 0;
    if (!attention(static_cast<std::uint8_t>(0x40 | device_), secondary)) {
      atn = false;
      return false;
    }
    data = true;
    atn = false;
    clk = false;
    return until_clk(true, 2000);
  }
  void unlisten() { attention_end(0x3F); }
  void untalk() { attention_end(0x5F); }

private:
  void attention_end(std::uint8_t command) {
    atn = true;
    clk = true;
    data = false;
    wait(1000);
    send(command, false);
    atn = false;
    wait(40);
    clk = false;
    data = false;
    wait(100);
  }

  Drive& drive_;
  int device_;
  int ticks_per_us_;
};

// ---- the DOS's operations, on any host with listen, talk, send, receive, unlisten, untalk and status ----

// OPEN with a secondary address and a name (the name's last byte with EOI).
template <class Host>
bool dos_open(Host& host, int secondary, std::string_view name) {
  if (!host.listen(static_cast<std::uint8_t>(0xF0 | secondary))) {
    host.unlisten();
    return false;
  }
  for (std::size_t i = 0; i < name.size(); ++i) {
    if (!host.send(static_cast<std::uint8_t>(name[i]), i + 1 == name.size())) {
      host.unlisten();
      return false;
    }
  }
  host.unlisten();
  return true;
}

template <class Host>
void dos_close(Host& host, int secondary) {
  if (host.listen(static_cast<std::uint8_t>(0xE0 | secondary))) {
    host.unlisten();
  }
}

// A channel read: TALK, the bytes to EOI (at most `limit`), UNTALK.
template <class Host>
std::vector<std::uint8_t> dos_read(Host& host, int secondary, std::size_t limit = 65536) {
  std::vector<std::uint8_t> out;
  if (!host.talk(static_cast<std::uint8_t>(0x60 | secondary))) {
    host.untalk();
    return out;
  }
  while (out.size() < limit) {
    const auto b = host.receive();
    if (!b) {
      break;
    }
    out.push_back(*b);
    if ((host.status & kStatusEoi) != 0) {
      break;
    }
  }
  host.untalk();
  return out;
}

// A channel write (the last byte with EOI).
template <class Host>
bool dos_write(Host& host, int secondary, const std::vector<std::uint8_t>& bytes) {
  if (!host.listen(static_cast<std::uint8_t>(0x60 | secondary))) {
    host.unlisten();
    return false;
  }
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    if (!host.send(bytes[i], i + 1 == bytes.size())) {
      host.unlisten();
      return false;
    }
  }
  host.unlisten();
  return true;
}

// The error channel (15) as text, without its CR: "00, OK,00,00".
template <class Host>
std::string dos_status(Host& host) {
  const auto bytes = dos_read(host, 15, 80);
  std::string s(bytes.begin(), bytes.end());
  while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) {
    s.pop_back();
  }
  return s;
}

// A command on channel 15 (PRINT#15).
template <class Host>
bool dos_command(Host& host, std::string_view command) {
  return dos_write(host, 15, std::vector<std::uint8_t>(command.begin(), command.end()));
}

// M-R: `count` bytes of the drive's memory as its 6502 reads them (its chips' registers too).
template <class Host>
std::vector<std::uint8_t> dos_memory_read(Host& host, std::uint16_t address, int count = 1) {
  const std::string command = {
      'M', '-', 'R', static_cast<char>(address & 0xFF), static_cast<char>(address >> 8), static_cast<char>(count)};
  if (!dos_command(host, command)) {
    return {};
  }
  return dos_read(host, 15, static_cast<std::size_t>(count));
}

// LOAD"name": the file's bytes (its load address first).
template <class Host>
std::vector<std::uint8_t> dos_load(Host& host, std::string_view name) {
  if (!dos_open(host, 0, name)) {
    return {};
  }
  auto bytes = dos_read(host, 0);
  dos_close(host, 0);
  return bytes;
}

// SAVE"name" with the bytes (the load address first).
template <class Host>
bool dos_save(Host& host, std::string_view name, const std::vector<std::uint8_t>& bytes) {
  if (!dos_open(host, 1, name)) {
    return false;
  }
  const bool ok = dos_write(host, 1, bytes);
  dos_close(host, 1);
  return ok;
}

// A sector read with U1 into a buffer channel ("#"): its 256 bytes.
template <class Host>
std::vector<std::uint8_t> dos_block_read(Host& host, int track, int sector) {
  if (!dos_open(host, 2, "#")) {
    return {};
  }
  dos_command(host, "U1 2 0 " + std::to_string(track) + " " + std::to_string(sector));
  auto bytes = dos_read(host, 2, 256);
  dos_close(host, 2);
  return bytes;
}

// ---- a disk made here ----

// The byte at `offset` of a sector no file uses: a pattern from its place on the disk.
inline std::uint8_t sector_pattern(int track, int sector, int offset) {
  return static_cast<std::uint8_t>(track * 7 + sector * 13 + offset);
}

inline std::size_t d64_offset(int track, int sector) {
  std::size_t n = 0;
  for (int t = 1; t < track; ++t) {
    n += static_cast<std::size_t>(devices::gcr_sectors(t));
  }
  return (n + static_cast<std::size_t>(sector)) * 256;
}

// 10 PRINT "DISK OK" at $0801, with its load address.
inline std::vector<std::uint8_t> basic_program(std::uint16_t start = 0x0801) {
  std::vector<std::uint8_t> line = {0x0A, 0x00, 0x99, 0x20, 0x22};
  for (const char c : std::string("DISK OK")) {
    line.push_back(static_cast<std::uint8_t>(c));
  }
  line.push_back(0x22);
  line.push_back(0x00);
  const auto next = static_cast<std::uint16_t>(start + 2 + line.size());
  std::vector<std::uint8_t> prg = {static_cast<std::uint8_t>(start & 0xFF), static_cast<std::uint8_t>(start >> 8),
                                   static_cast<std::uint8_t>(next & 0xFF), static_cast<std::uint8_t>(next >> 8)};
  prg.insert(prg.end(), line.begin(), line.end());
  prg.push_back(0x00);
  prg.push_back(0x00);
  return prg;
}

// A 35-track D64 named `name` with the ID `id`: the BAM, a directory, HELLO (basic_program()) at 17/0, and every free
// sector filled with sector_pattern.
inline std::vector<std::uint8_t> make_test_d64(std::string_view name = "VITRINE", std::string_view id = "VT") {
  std::vector<std::uint8_t> d(683 * 256, 0);
  for (int t = 1; t <= 35; ++t) {
    for (int s = 0; s < devices::gcr_sectors(t); ++s) {
      auto* sector = d.data() + d64_offset(t, s);
      for (int i = 0; i < 256; ++i) {
        sector[i] = sector_pattern(t, s, i);
      }
    }
  }
  auto* bam = d.data() + d64_offset(18, 0);
  std::memset(bam, 0, 256);
  bam[0] = 18;
  bam[1] = 1;
  bam[2] = 0x41; // 'A': the DOS's format
  for (int t = 1; t <= 35; ++t) {
    auto* entry = bam + 4 * t;
    const int sectors = devices::gcr_sectors(t);
    // in use: the BAM and the directory (18/0, 18/1) and HELLO (17/0); the counts match the bitmaps
    const std::uint32_t used = t == 18 ? 0x3u : t == 17 ? 0x1u : 0u;
    entry[0] = static_cast<std::uint8_t>(sectors - (t == 18 ? 2 : t == 17 ? 1 : 0));
    const std::uint32_t free = ((1u << sectors) - 1) & ~used;
    entry[1] = static_cast<std::uint8_t>(free);
    entry[2] = static_cast<std::uint8_t>(free >> 8);
    entry[3] = static_cast<std::uint8_t>(free >> 16);
  }
  std::memset(bam + 0x90, 0xA0, 0x1B);
  std::memcpy(bam + 0x90, name.data(), name.size());
  bam[0xA2] = static_cast<std::uint8_t>(id[0]);
  bam[0xA3] = static_cast<std::uint8_t>(id[1]);
  bam[0xA5] = '2';
  bam[0xA6] = 'A';
  auto* dir = d.data() + d64_offset(18, 1);
  std::memset(dir, 0, 256);
  dir[0] = 0;
  dir[1] = 0xFF;
  dir[2] = 0x82; // PRG, closed
  dir[3] = 17;
  dir[4] = 0;
  std::memset(dir + 5, 0xA0, 16);
  std::memcpy(dir + 5, "HELLO", 5);
  dir[30] = 1; // one block
  const auto prg = basic_program();
  auto* file = d.data() + d64_offset(17, 0);
  std::memset(file, 0, 256);
  file[0] = 0;
  file[1] = static_cast<std::uint8_t>(1 + prg.size()); // the last byte used
  std::memcpy(file + 2, prg.data(), prg.size());
  return d;
}

// A directory listing's bytes ("$" loaded) as LIST shows them: each line's number (the blocks), then its text, the
// reverse-on code and other controls as spaces.
inline std::string listing_text(const std::vector<std::uint8_t>& bytes) {
  std::string s;
  std::size_t i = 2; // (past the load address)
  while (i + 4 <= bytes.size() && (bytes[i] != 0 || bytes[i + 1] != 0)) {
    s += std::to_string(bytes[i + 2] | bytes[i + 3] << 8) + ' ';
    for (i += 4; i < bytes.size() && bytes[i] != 0; ++i) {
      s += bytes[i] >= 0x20 && bytes[i] < 0x80 ? static_cast<char>(bytes[i]) : ' ';
    }
    s += '\n';
    ++i;
  }
  return s;
}

// A file's bytes from a CBM DOS image (a D64, a D71 or a D81's sectors, through `offset(track, sector)`): the
// directory from `dir_track`/`dir_sector`, then the file's chain of sectors. Nothing if it isn't listed.
template <class Offset>
std::optional<std::vector<std::uint8_t>> cbm_file(const std::vector<std::uint8_t>& image, std::string_view name,
                                                  int dir_track, int dir_sector, Offset offset) {
  int track = dir_track, sector = dir_sector;
  for (int guard = 0; guard < 40 && track != 0; ++guard) {
    const auto* dir = image.data() + offset(track, sector);
    for (int e = 0; e < 8; ++e) {
      const auto* entry = dir + e * 32;
      if (entry[2] == 0 || std::memcmp(entry + 5, name.data(), name.size()) != 0 ||
          (name.size() < 16 && entry[5 + name.size()] != 0xA0)) {
        continue;
      }
      std::vector<std::uint8_t> out;
      int t = entry[3], s = entry[4];
      for (int blocks = 0; blocks < 4000 && t != 0; ++blocks) {
        const auto* block = image.data() + offset(t, s);
        const int last = block[0] == 0 ? block[1] : 255;
        out.insert(out.end(), block + 2, block + last + 1);
        t = block[0];
        s = block[1];
      }
      return out;
    }
    track = dir[0];
    sector = dir[1];
  }
  return std::nullopt;
}

inline std::optional<std::vector<std::uint8_t>> d64_file(const std::vector<std::uint8_t>& d64, std::string_view name) {
  return cbm_file(d64, name, 18, 1, [](int t, int s) { return d64_offset(t, s); });
}

} // namespace vitrine::test
