// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/jaguar/program_file.h"

#include "cores/jaguar/memory.h"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::jaguar {
namespace {

constexpr std::uint32_t kHeaderSize = 0x2000; // of a cartridge: the boot ROM's check, and where it starts
constexpr std::uint32_t kStartPlace = 0x404;
constexpr std::uint32_t kUsualStart = 0x4000; // of a program in the DRAM, and the end of the boot ROM's stack
constexpr std::uint32_t kCartridgeEnd = Memory::kCartridgeStart + Memory::kCartridgeSize;

class Reader {
public:
  explicit Reader(std::span<const std::uint8_t> image) : image_(image) {}

  [[nodiscard]] std::uint32_t word(std::size_t at) const {
    return at + 2 <= image_.size() ? static_cast<std::uint32_t>(image_[at] << 8 | image_[at + 1]) : 0;
  }
  [[nodiscard]] std::uint32_t longword(std::size_t at) const { return word(at) << 16 | word(at + 2); }
  [[nodiscard]] std::span<const std::uint8_t> part(std::size_t at, std::size_t size) const {
    if (at > image_.size() || size > image_.size() - at)
      throw std::runtime_error("This Jaguar program ends too early: part of the file is missing.");
    return image_.subspan(at, size);
  }
  [[nodiscard]] std::span<const std::uint8_t> rest(std::size_t at) const {
    return image_.subspan(std::min(at, image_.size()));
  }

private:
  std::span<const std::uint8_t> image_;
};

void place(ProgramFile& program, std::uint32_t address, std::span<const std::uint8_t> bytes) {
  if (bytes.empty())
    return;
  if (address < Memory::kRamSize && bytes.size() <= Memory::kRamSize - address) {
    program.memory.push_back({address, {bytes.begin(), bytes.end()}});
    return;
  }
  if (address < Memory::kCartridgeStart || address >= kCartridgeEnd || bytes.size() > kCartridgeEnd - address)
    throw std::runtime_error("This Jaguar program has a part that is for neither the memory nor the cartridge.");
  const std::size_t at = address - Memory::kCartridgeStart;
  if (program.cartridge.size() < at + bytes.size())
    program.cartridge.resize(at + bytes.size(), 0xFF);
  std::ranges::copy(bytes, program.cartridge.begin() + static_cast<std::ptrdiff_t>(at));
}

void read_coff(ProgramFile& program, const Reader& file) {
  constexpr std::size_t kFileHeader = 20;
  constexpr std::size_t kSectionHeader = 40;
  constexpr std::uint32_t kEmptySection = 0x80; // memory that the program uses, with nothing in the file
  program.start = file.longword(kFileHeader + 16);
  std::size_t at = kFileHeader + file.word(16);
  for (std::uint32_t section = 0; section < file.word(2); ++section, at += kSectionHeader) {
    const std::uint32_t from = file.longword(at + 20);
    if (from != 0 && (file.longword(at + 36) & kEmptySection) == 0)
      place(program, file.longword(at + 8), file.part(from, file.longword(at + 16)));
  }
}

void read_absolute(ProgramFile& program, const Reader& file) {
  constexpr std::size_t kHeader = 36;
  const std::uint32_t text = file.longword(2);
  program.start = file.longword(22);
  place(program, *program.start, file.part(kHeader, text));
  place(program, file.longword(28), file.part(std::size_t{kHeader} + text, file.longword(6)));
}

// The size in it isn't to be relied on, so it is the rest of the file.
void read_server(ProgramFile& program, const Reader& file) {
  program.start = file.longword(0x2A);
  place(program, file.longword(0x22), file.rest(0x2E));
}

bool ends_with(const std::string& name, std::string_view ending) {
  return name.size() >= ending.size() &&
         std::ranges::equal(ending, std::string_view(name).substr(name.size() - ending.size()),
                            [](char wanted, char letter) {
                              return wanted == (letter >= 'A' && letter <= 'Z' ? letter + ('a' - 'A') : letter);
                            });
}

} // namespace

ProgramFile read_program_file(std::span<const std::uint8_t> image, const std::string& name) {
  constexpr std::uint32_t kCoff = 0x0150;
  constexpr std::uint32_t kAbsolute = 0x601B;
  constexpr std::uint32_t kServer = 0x601A;
  constexpr std::uint32_t kServerMark = 0x4A414752; // "JAGR"
  constexpr std::size_t kCoffOptional = 0x1C;
  ProgramFile program;
  const Reader file(image);
  if (file.word(0) == kCoff && file.word(16) == kCoffOptional) {
    read_coff(program, file);
  } else if (file.word(0) == kAbsolute) {
    read_absolute(program, file);
  } else if (file.word(0) == kServer && file.longword(0x1C) == kServerMark) {
    read_server(program, file);
  } else {
    const std::uint32_t start = file.longword(kStartPlace);
    const bool whole = start >= Memory::kCartridgeStart && start < kCartridgeEnd;
    if (!whole && ends_with(name, ".rom")) {
      program.start = Memory::kCartridgeStart + kHeaderSize;
      place(program, *program.start, image);
    } else if (!whole && (ends_with(name, ".abs") || ends_with(name, ".cof") || ends_with(name, ".jag"))) {
      program.start = kUsualStart;
      place(program, kUsualStart, image);
    } else {
      if (image.size() < kHeaderSize || image.size() > Memory::kCartridgeSize)
        throw std::runtime_error("A Jaguar cartridge has between 8K and 6M.");
      program.cartridge.assign(image.begin(), image.end());
    }
  }
  if (program.start && program.memory.empty() && program.cartridge.empty())
    throw std::runtime_error("There is nothing in this Jaguar program.");
  return program;
}

} // namespace vitrine::cores::jaguar
