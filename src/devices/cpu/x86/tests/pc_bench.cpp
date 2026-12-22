// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/x86/tests/pc_bench.h"

#include "devices/storage/floppy/media/mfm_format.h"

#include <fstream>
#include <iterator>

namespace vitrine::x86_tests {

std::vector<std::uint8_t> ibm_rom(const std::string& name) {
  const std::filesystem::path path =
      std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/ibmpc" / name;
  std::ifstream stream(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::vector<std::string> text_page(const std::uint8_t* memory, int columns, int rows) {
  std::vector<std::string> lines;
  for (int row = 0; row < rows; ++row) {
    std::string line;
    for (int column = 0; column < columns; ++column) {
      const std::uint8_t character = memory[(row * columns + column) * 2];
      line += character >= 0x20 && character < 0x7F ? static_cast<char>(character) : ' ';
    }
    line.erase(line.find_last_not_of(' ') + 1);
    lines.push_back(line);
  }
  return lines;
}

DisketteAdapter::DisketteAdapter(std::int64_t clock_hz) : drive_(devices::FloppyDriveProfile::kFloppy525Pc360) {
  fdc_.host = this;
  fdc_.drives[0] = &drive_;
  fdc_.ready_tied = true;
  fdc_.ready_all_units = true;
  fdc_.ready_changes_share_irq = true;
  fdc_.configure_timing(clock_hz);
  fdc_.reset();
}

std::uint8_t DisketteAdapter::read(int port) {
  switch (port) {
  case 4: return fdc_.read_status();
  case 5: return fdc_.read_data();
  default: return 0xFF;
  }
}

void DisketteAdapter::write(int port, std::uint8_t value) {
  if (port == 2) {
    const bool held = (output_ & 0x04) == 0;
    output_ = value;
    drive_.motor_on = (value & 0x10) != 0;
    if (held && (value & 0x04) != 0) {
      fdc_.reset();
    }
  } else if (port == 5) {
    fdc_.write_data(value);
  }
}

std::shared_ptr<devices::FluxDisk> boot_disk(const std::string& text) {
  constexpr std::array<std::uint8_t, 40> kBoot = {
      0x31, 0xC0,                   // XOR AX, AX
      0x8E, 0xD8,                   // MOV DS, AX
      0x8E, 0xC0,                   // MOV ES, AX
      0xB8, 0x07, 0x02,             // MOV AX, 0207h: seven sectors (this BIOS stops at the eighth)
      0xBB, 0x00, 0x80,             // MOV BX, 8000h
      0xB9, 0x02, 0x01,             // MOV CX, 0102h: cylinder 1, from sector 2
      0xBA, 0x00, 0x01,             // MOV DX, 0100h: head 1, drive 0
      0xCD, 0x13,                   // INT 13h
      0x72, 0x12,                   // JC stop
      0xBE, 0x00, 0x8C,             // MOV SI, 8C00h: the last of them
      0xFC,                         // CLD
      0xAC,                         // next: LODSB
      0x08, 0xC0,                   // OR AL, AL
      0x74, 0x09,                   // JZ stop
      0xB4, 0x0E,                   // MOV AH, 0Eh
      0xBB, 0x07, 0x00,             // MOV BX, 7
      0xCD, 0x10,                   // INT 10h
      0xEB, 0xF2                    // JMP next
  };
  constexpr std::size_t kStop = kBoot.size();
  std::vector<std::uint8_t> image(368640);
  std::copy(kBoot.begin(), kBoot.end(), image.begin());
  image[kStop] = 0xEB; // stop: JMP stop
  image[kStop + 1] = 0xFE;
  image[510] = 0x55;
  image[511] = 0xAA;
  constexpr std::size_t kTextSector = (1 * 2 + 1) * 9 + 7;
  for (std::size_t i = 0; i < text.size(); ++i) {
    image[kTextSector * 512 + i] = static_cast<std::uint8_t>(text[i]);
  }
  auto disk = std::make_shared<devices::FluxDisk>();
  for (int track = 0; track < 80; ++track) {
    std::vector<devices::TrackSector> sectors(9);
    for (int i = 0; i < 9; ++i) {
      devices::TrackSector& sector = sectors[static_cast<std::size_t>(i)];
      sector.c = static_cast<std::uint8_t>(track / 2);
      sector.h = static_cast<std::uint8_t>(track % 2);
      sector.r = static_cast<std::uint8_t>(i + 1);
      sector.n = 2;
      const auto data = image.begin() + (track * 9 + i) * 512;
      sector.data.assign(data, data + 512);
    }
    disk->set_track(track / 2, track % 2, devices::mfm_format::build_standard_track(sectors, 80));
  }
  return disk;
}

std::string joined(const std::vector<std::string>& lines) {
  std::string text;
  for (const std::string& line : lines) {
    if (!line.empty()) {
      text += line + "\n";
    }
  }
  return text;
}

} // namespace vitrine::x86_tests
