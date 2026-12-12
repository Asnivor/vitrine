// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VIC-20's program files and tapes (the C64 core's tape_media.cpp and program_disk.cpp, which are Vitrine's
// own, adapted): PRG, P00 (PC64's wrapper), T64 (a container of files), TAP; and a D64 made of program files, as
// "Inside Commodore DOS" lays one out.

#include "cores/vic20/media.h"

#include "devices/storage/floppy/media/gcr_disk.h"
#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <stdexcept>
#include <string>

namespace vitrine::cores::vic20 {

namespace {

namespace cbm = devices::cbm_tape;

std::uint32_t gap(std::uint32_t hz, double seconds) { return static_cast<std::uint32_t>(hz * seconds); }

// A file name as PETSCII: the name without its extension, upper case, 16 characters at most.
std::string petscii_name(std::string_view name) {
  if (const auto slash = name.find_last_of("/\\"); slash != std::string_view::npos) {
    name = name.substr(slash + 1);
  }
  if (const auto dot = name.find_last_of('.'); dot != std::string_view::npos) {
    name = name.substr(0, dot);
  }
  std::string out;
  for (const char c : name) {
    if (out.size() == 16) {
      break;
    }
    const auto u = static_cast<unsigned char>(std::toupper(static_cast<unsigned char>(c)));
    out += u >= 0x20 && u < 0x5B ? static_cast<char>(u) : ' ';
  }
  return out;
}

void append_file(std::vector<std::uint32_t>& out, std::string_view name, std::uint16_t start,
                 std::span<const std::uint8_t> data, std::uint32_t hz) {
  if (!out.empty()) {
    out.push_back(gap(hz, 2.0));
  }
  const auto type = is_basic_start(start) ? cbm::FileType::Relocatable : cbm::FileType::Program;
  const auto pulses = cbm::encode_file(name, type, start, data, gap(hz, 0.5));
  out.insert(out.end(), pulses.begin(), pulses.end());
}

bool is_t64(std::span<const std::uint8_t> d) {
  return d.size() >= 64 && std::memcmp(d.data(), "C64", 3) == 0 &&
         (std::memcmp(d.data(), "C64 tape image file", 19) == 0 || std::memcmp(d.data(), "C64S tape", 9) == 0);
}

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at] | d[at + 1] << 8 | d[at + 2] << 16) | static_cast<std::uint32_t>(d[at + 3]) << 24;
}

std::string lower(std::string_view s) {
  std::string out(s);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::size_t sector_index(int track, int sector) {
  std::size_t n = 0;
  for (int t = 1; t < track; ++t) {
    n += static_cast<std::size_t>(devices::gcr_sectors(t));
  }
  return (n + static_cast<std::size_t>(sector)) * 256;
}

} // namespace

bool is_basic_start(std::uint16_t address) { return address == 0x0401 || address == 0x1001 || address == 0x1201; }

bool is_program_file(std::span<const std::uint8_t> image, std::string_view name) {
  if (is_t64(image)) {
    return true;
  }
  const std::string l = lower(name);
  return image.size() >= 3 && (l.ends_with(".prg") || l.ends_with(".p00"));
}

std::vector<ProgramFile> program_files(std::span<const std::uint8_t> image, std::string_view name) {
  std::vector<ProgramFile> files;
  if (is_t64(image)) {
    const int entries = image[34] | image[35] << 8;
    for (int i = 0; i < entries; ++i) {
      const std::size_t e = 64 + static_cast<std::size_t>(i) * 32;
      if (e + 32 > image.size() || image[e] != 1) {
        continue;
      }
      const auto start = static_cast<std::uint16_t>(image[e + 2] | image[e + 3] << 8);
      const auto end = static_cast<std::uint16_t>(image[e + 4] | image[e + 5] << 8);
      const std::size_t offset = le32(image, e + 8);
      std::size_t length = end > start ? static_cast<std::size_t>(end - start) : 0;
      if (offset >= image.size()) {
        continue;
      }
      length = std::min(length == 0 ? image.size() - offset : length, image.size() - offset);
      std::string file(reinterpret_cast<const char*>(image.data() + e + 16), 16);
      while (!file.empty() && (file.back() == ' ' || file.back() == '\0' || file.back() == '\xA0')) {
        file.pop_back();
      }
      const auto body = image.subspan(offset, length);
      files.push_back({file, start, {body.begin(), body.end()}});
    }
    if (files.empty()) {
      throw std::runtime_error(std::string(name) + ": the T64 holds no files");
    }
    return files;
  }
  if (!is_program_file(image, name)) {
    throw std::runtime_error(std::string(name) + " is not a program file (PRG, P00 or T64)");
  }
  auto body = image;
  std::string file = petscii_name(name);
  if (lower(name).ends_with(".p00")) {
    if (image.size() < 28 || std::memcmp(image.data(), "C64File", 7) != 0) {
      throw std::runtime_error(std::string(name) + " is not a P00 file");
    }
    file.assign(reinterpret_cast<const char*>(image.data() + 8), 16);
    file.erase(std::find(file.begin(), file.end(), '\0'), file.end());
    body = image.subspan(26);
  }
  const auto start = static_cast<std::uint16_t>(body[0] | body[1] << 8);
  const auto data = body.subspan(2);
  files.push_back({file, start, {data.begin(), data.end()}});
  return files;
}

std::vector<std::uint32_t> tape_pulses(std::span<const std::uint8_t> image, std::string_view name, std::uint32_t cpu_hz) {
  if (devices::is_c64_tap(image)) {
    try {
      return devices::read_c64_tap_pulses(image, cpu_hz);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
  }
  if (!is_program_file(image, name)) {
    throw std::runtime_error(std::string(name) + " is not a tape the VIC-20 reads (TAP, or a PRG or T64 file)");
  }
  std::vector<std::uint32_t> out;
  for (const auto& f : program_files(image, name)) {
    append_file(out, f.name, f.load, f.data, cpu_hz);
  }
  return out;
}

std::vector<std::uint8_t> program_disk(std::span<const ProgramFile> files) {
  std::vector<std::uint8_t> d(683 * 256, 0);
  std::vector<std::vector<bool>> used(36);
  for (int t = 1; t <= 35; ++t) {
    used[static_cast<std::size_t>(t)].assign(static_cast<std::size_t>(devices::gcr_sectors(t)), false);
  }
  used[18][0] = true;
  int track = 1, sector = 0;
  const auto next_free = [&]() -> std::pair<int, int> {
    for (; track <= 35; ++track, sector = 0) {
      if (track == 18) {
        continue;
      }
      for (; sector < devices::gcr_sectors(track); ++sector) {
        if (!used[static_cast<std::size_t>(track)][static_cast<std::size_t>(sector)]) {
          used[static_cast<std::size_t>(track)][static_cast<std::size_t>(sector)] = true;
          return {track, sector};
        }
      }
    }
    throw std::runtime_error("the program files don't fit on a 1541 disk");
  };
  int dir_sector = 1;
  used[18][1] = true;
  std::uint8_t* dir = d.data() + sector_index(18, 1);
  dir[1] = 0xFF;
  int entry = 0;
  for (const auto& f : files) {
    if (entry == 8) {
      const int next = dir_sector + 1;
      used[18][static_cast<std::size_t>(next)] = true;
      dir[0] = 18;
      dir[1] = static_cast<std::uint8_t>(next);
      dir_sector = next;
      dir = d.data() + sector_index(18, next);
      dir[1] = 0xFF;
      entry = 0;
    }
    std::vector<std::uint8_t> body = {static_cast<std::uint8_t>(f.load), static_cast<std::uint8_t>(f.load >> 8)};
    body.insert(body.end(), f.data.begin(), f.data.end());
    const std::size_t blocks = (body.size() + 253) / 254;
    auto [t, s] = next_free();
    const int first_t = t, first_s = s;
    for (std::size_t b = 0; b < blocks; ++b) {
      auto* blk = d.data() + sector_index(t, s);
      const std::size_t from = b * 254;
      const std::size_t n = std::min<std::size_t>(254, body.size() - from);
      std::memcpy(blk + 2, body.data() + from, n);
      if (b + 1 < blocks) {
        const auto [nt, ns] = next_free();
        blk[0] = static_cast<std::uint8_t>(nt);
        blk[1] = static_cast<std::uint8_t>(ns);
        t = nt;
        s = ns;
      } else {
        blk[0] = 0;
        blk[1] = static_cast<std::uint8_t>(n + 1);
      }
    }
    auto* e = dir + entry * 32;
    e[2] = 0x82;  // PRG, closed
    e[3] = static_cast<std::uint8_t>(first_t);
    e[4] = static_cast<std::uint8_t>(first_s);
    std::memset(e + 5, 0xA0, 16);
    std::memcpy(e + 5, f.name.data(), std::min<std::size_t>(16, f.name.size()));
    e[0x1E] = static_cast<std::uint8_t>(blocks);
    e[0x1F] = static_cast<std::uint8_t>(blocks >> 8);
    ++entry;
  }
  auto* bam = d.data() + sector_index(18, 0);
  bam[0] = 18;
  bam[1] = 1;
  bam[2] = 0x41;
  for (int t = 1; t <= 35; ++t) {
    auto* e = bam + 4 * t;
    std::uint32_t bits = 0;
    int free = 0;
    for (int s = 0; s < devices::gcr_sectors(t); ++s) {
      if (!used[static_cast<std::size_t>(t)][static_cast<std::size_t>(s)]) {
        bits |= 1u << s;
        ++free;
      }
    }
    e[0] = static_cast<std::uint8_t>(free);
    e[1] = static_cast<std::uint8_t>(bits);
    e[2] = static_cast<std::uint8_t>(bits >> 8);
    e[3] = static_cast<std::uint8_t>(bits >> 16);
  }
  std::memset(bam + 0x90, 0xA0, 0x1B);
  std::memcpy(bam + 0x90, "VITRINE", 7);
  bam[0xA2] = 'V';
  bam[0xA3] = 'T';
  bam[0xA5] = '2';
  bam[0xA6] = 'A';
  return d;
}

} // namespace vitrine::cores::vic20
