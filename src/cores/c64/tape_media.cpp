// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// T64: a 64-byte header ("C64 tape image file" or "C64S tape..."; the directory's size and how many entries are
// used at 34 and 36), then 32-byte entries: the entry's type (1 a file), the C64 file type, the start and end
// addresses, the file's offset in the container (32 bits, at 8), and its name (16 bytes of PETSCII, at 16).

#include "cores/c64/tape_media.h"

#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <stdexcept>
#include <string>

namespace vitrine::cores::c64 {

namespace {

namespace cbm = devices::cbm_tape;

// Half a second of quiet between a header and its program, and two between files.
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
  const auto type = start == 0x0801 ? cbm::FileType::Relocatable : cbm::FileType::Program;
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

} // namespace

bool is_program_file(std::span<const std::uint8_t> image, std::string_view name) {
  if (is_t64(image)) {
    return true;
  }
  std::string lower(name);
  std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return image.size() >= 3 && (lower.ends_with(".prg") || lower.ends_with(".p00"));
}

std::vector<ProgramFile> program_files(std::span<const std::uint8_t> image, std::string_view name) {
  std::vector<ProgramFile> files;
  if (is_t64(image)) {
    const int entries = image[34] | image[35] << 8;
    for (int i = 0; i < entries; ++i) {
      const std::size_t e = 64 + static_cast<std::size_t>(i) * 32;
      if (e + 32 > image.size() || image[e] != 1) {
        continue;  // past the directory, or an unused entry
      }
      const auto start = static_cast<std::uint16_t>(image[e + 2] | image[e + 3] << 8);
      const auto end = static_cast<std::uint16_t>(image[e + 4] | image[e + 5] << 8);
      const std::size_t offset = le32(image, e + 8);
      // (many T64s have a wrong end address: the file runs on to the container's end at most)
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
  // a PRG: anything else with a load address and at least a byte (by the name's extension)
  if (!is_program_file(image, name)) {
    throw std::runtime_error(std::string(name) + " is not a program file (PRG, P00 or T64)");
  }
  std::string lower(name);
  std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  auto body = image;
  std::string file = petscii_name(name);
  if (lower.ends_with(".p00")) {
    // PC64's wrapper: "C64File", a NUL, the PETSCII name (16 bytes), two bytes; then the PRG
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
    throw std::runtime_error(std::string(name) + " is not a tape the C64 reads (TAP, or a PRG or T64 file)");
  }
  std::vector<std::uint32_t> out;
  for (const auto& f : program_files(image, name)) {
    append_file(out, f.name, f.load, f.data, cpu_hz);
  }
  return out;
}

} // namespace vitrine::cores::c64
