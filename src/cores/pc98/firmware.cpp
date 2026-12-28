// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/firmware.h"

#include "emu/midi_module.h"

#include <stdexcept>
#include <string>

namespace vitrine::cores::pc98 {
namespace {

// Empty if it isn't there.
std::vector<std::uint8_t> find(const emu::CoreCreateParams& params, const char* id, std::size_t size) {
  if (params.firmware) {
    if (auto bytes = params.firmware(id); bytes && bytes->size() == size) {
      return std::move(*bytes);
    }
  }
  return {};
}

std::vector<std::uint8_t> load(const emu::CoreCreateParams& params, const char* id, std::size_t size) {
  std::vector<std::uint8_t> bytes = find(params, id, size);
  if (bytes.empty()) {
    for (const emu::FirmwareRequirement& file : firmware_files()) {
      if (file.id == id) {
        throw std::runtime_error("The PC-98 needs its " + std::string(file.description) + ".");
      }
    }
    throw std::runtime_error("The PC-98's ROMs are missing.");
  }
  return bytes;
}

// A pair of 8-bit ROMs side by side, `even` on the low half of the bus.
std::vector<std::uint8_t> interleave(std::span<const std::uint8_t> even, std::span<const std::uint8_t> odd) {
  std::vector<std::uint8_t> result(even.size() * 2);
  for (std::size_t i = 0; i < even.size(); ++i) {
    result[i * 2] = even[i];
    result[i * 2 + 1] = odd[i];
  }
  return result;
}

std::vector<std::uint8_t> vm_bios(const emu::CoreCreateParams& params) {
  const auto even = load(params, "pc98.vm.3a", 0x8000);
  const auto odd = load(params, "pc98.vm.2a", 0x8000);
  const auto top_even = load(params, "pc98.vm.4a", 0x4000);
  const auto top_odd = load(params, "pc98.vm.1a", 0x4000);
  // The two 32 KB ROMs have their halves the other way about: A14 is inverted.
  std::vector<std::uint8_t> bios;
  for (const std::size_t half : {std::size_t{0x4000}, std::size_t{0}}) {
    const auto part = interleave(std::span(even).subspan(half, 0x4000), std::span(odd).subspan(half, 0x4000));
    bios.insert(bios.end(), part.begin(), part.end());
  }
  const auto top = interleave(top_even, top_odd);
  bios.insert(bios.end(), top.begin(), top.end());
  return bios;
}

// The later machines have one 256 KB ROM with everything in it, in 32 KB banks.
constexpr std::size_t kBank = 0x8000;

std::vector<std::uint8_t> whole_rom(const Machine& machine, const emu::CoreCreateParams& params) {
  if (machine.model == "us") {
    return load(params, "pc98.us.rom", 0x80000);
  }
  if (machine.model == "as") {
    return load(params, "pc98.as.rom", 0x80000);
  }
  if (machine.model == "fs") {
    return interleave(load(params, "pc98.fs.even", 0x20000), load(params, "pc98.fs.odd", 0x20000));
  }
  std::vector<std::uint8_t> rom;
  static constexpr std::array<const char*, 8> kBanks{"pc98.bx2.bank0", "pc98.bx2.bank1", "pc98.bx2.bank2",
                                                     "pc98.bx2.bank3", "pc98.bx2.bank4", "pc98.bx2.bank5",
                                                     "pc98.bx2.bank6", "pc98.bx2.bank7"};
  for (const char* bank : kBanks) {
    const auto bytes = load(params, bank, kBank);
    rom.insert(rom.end(), bytes.begin(), bytes.end());
  }
  return rom;
}

void take_whole_rom(RomSet& roms, const std::vector<std::uint8_t>& rom, const Machine& machine) {
  const auto part = [&](std::size_t from, std::size_t size) {
    const auto start = rom.begin() + static_cast<std::ptrdiff_t>(from);
    return std::vector<std::uint8_t>(start, start + static_cast<std::ptrdiff_t>(size));
  };
  roms.itf = part(4 * kBank, kBank);
  roms.bios = part(5 * kBank, 3 * kBank);
  if (machine.hard_disks == HardDiskBus::Sasi) {
    roms.disk = part(0x17000, 0x1000);
    roms.disk_at = 0xD7000;
  } else {
    roms.disk = part(0x18000, 0x2000);
    roms.disk_at = 0xD8000;
  }
  if (machine.rom_overlay) {
    // The start-up code adds bank 4 up and carries on in it: it is the start-up code's own.
    roms.overlays[4] = machine.hidden_switches ? part(2 * kBank, kBank) : roms.itf;
    roms.overlays[6] = part(3 * kBank, kBank);
  }
}

} // namespace

std::span<const emu::FirmwareRequirement> firmware_files() {
  // The hashes are MAME's (src/mame/nec/pc9801.cpp and src/devices/bus/cbus/pc9801_26.cpp).
  // Its "bad" dumps are of ROMs read out of a running machine: they work, and nothing better is known.
  constexpr auto kFromMachine = emu::KnownDump::Status::Acceptable;
  static const auto kFiles = emu::with_midi_module_firmware({
      {"pc98.characters",
       "character ROM (main_board_12f_d2364ec.bin)",
       true,
       {{"8dbd2f25daeed545ea2c74d849f0a209ceaf4dd7", 8192, "main_board_12f_d2364ec.bin"}}},
      {"pc98.kanji-even",
       "kanji ROM, even half (main_board_12h_231000.bin)",
       true,
       {{"36c935c0f26c02a2b1ea46f5b6cd03fc11c7b003", 131072, "main_board_12h_231000.bin"}}},
      {"pc98.kanji-odd",
       "kanji ROM, odd half (main_board_10h_231000.bin)",
       true,
       {{"85a18ad40e281e68071f91800201e43d78fb4f1c", 131072, "main_board_10h_231000.bin"}}},
      {"pc98.kanji-extra",
       "kanji ROM, the rest (main_board_8h_d23256ac.bin)",
       true,
       {{"cdab480ae0dad9d128e52afb15e6c0b2b122cc3f", 32768, "main_board_8h_d23256ac.bin"}}},
      {"pc98.vm.1a",
       "PC-9801VM's BIOS ROM 1A (cpu_board_1a_23128e.bin)",
       true,
       {{"1ed318b774340bd532ef02ac02f39a012354dbf8", 16384, "cpu_board_1a_23128e.bin"}}},
      {"pc98.vm.2a",
       "PC-9801VM's BIOS ROM 2A (cpu_board_2a_d23c256ec.bin)",
       true,
       {{"e50ec5ae38f00dbfd156288dd42c7f2a2bf8bc35", 32768, "cpu_board_2a_d23c256ec.bin"}}},
      {"pc98.vm.3a",
       "PC-9801VM's BIOS ROM 3A (cpu_board_3a_23c256e.bin)",
       true,
       {{"32acb7eee779a31838a17ce51b05a9a987af4099", 32768, "cpu_board_3a_23c256e.bin"}}},
      {"pc98.vm.4a",
       "PC-9801VM's BIOS ROM 4A (cpu_board_4a_d23128ec.bin)",
       true,
       {{"cc9584b8e56b391f103e9d559d397d0bc6d00b35", 16384, "cpu_board_4a_d23128ec.bin"}}},
      {"pc98.ux.itf",
       "PC-9801UX's start-up ROM (itf_ux.rom)",
       false,
       {{"61bb210d64c7264be939b11df1e9cd14ffeee3c9", 32768, "itf_ux.rom"}}},
      // Read out of a running machine's memory: MAME marks it as a bad dump.
      {"pc98.ux.bios",
       "PC-9801UX's BIOS (bios_ux.rom)",
       false,
       {{"bfe458f671d90692104d0640730972ca8dc0a100", 98304, "bios_ux.rom", kFromMachine}}},
      {"pc98.us.rom",
       "PC-9801US's ROM (lrh8a00.bin)",
       false,
       {{"01c805274ca943c1febedda5ad85ba532aac949c", 524288, "lrh8a00.bin"}}},
      {"pc98.fs.even",
       "PC-9801FS's ROM, even half (kqx01_00.bin)",
       false,
       {{"9ae48fbe7b8ab7144e045e183ed88d2544d9a61c", 131072, "kqx01_00.bin"}}},
      {"pc98.fs.odd",
       "PC-9801FS's ROM, odd half (kqx02_00.bin)",
       false,
       {{"2ab0ae817e9abed984544c920182689127550ce3", 131072, "kqx02_00.bin"}}},
      // Read out of a running machine's memory too.
      {"pc98.bx2.bank0",
       "PC-9801BX2's ROM, bank 0 (pc98bank0.bin)",
       false,
       {{"cf8e6a5679cca7761481abef0ba4b35ead39efdb", 32768, "pc98bank0.bin", kFromMachine}}},
      {"pc98.bx2.bank1",
       "PC-9801BX2's ROM, bank 1 (pc98bank1.bin)",
       false,
       {{"2c4fd27eb598f4b8a00f3e86941ba27007d58e47", 32768, "pc98bank1.bin", kFromMachine}}},
      {"pc98.bx2.bank2",
       "PC-9801BX2's ROM, bank 2 (pc98bank2.bin)",
       false,
       {{"9c31e8ac85d78fa779d6bbc2095557065294ec09", 32768, "pc98bank2.bin", kFromMachine}}},
      {"pc98.bx2.bank3",
       "PC-9801BX2's ROM, bank 3 (pc98bank3.bin)",
       false,
       {{"c1022a3b2be4d2a1e43914df9e4605254e5f99d5", 32768, "pc98bank3.bin", kFromMachine}}},
      {"pc98.bx2.bank4",
       "PC-9801BX2's ROM, bank 4 (pc98bank4.bin)",
       false,
       {{"12c8a166b8c6ebbef85568b67e1f098562883365", 32768, "pc98bank4.bin", kFromMachine}}},
      {"pc98.bx2.bank5",
       "PC-9801BX2's ROM, bank 5 (pc98bank5.bin)",
       false,
       {{"e23571273b7cad01aa116cb7414c5115a1093f85", 32768, "pc98bank5.bin", kFromMachine}}},
      {"pc98.bx2.bank6",
       "PC-9801BX2's ROM, bank 6 (pc98bank6.bin)",
       false,
       {{"cad47f09075ffe4f7b51bb937c9f716c709d4596", 32768, "pc98bank6.bin", kFromMachine}}},
      {"pc98.bx2.bank7",
       "PC-9801BX2's ROM, bank 7 (pc98bank7.bin)",
       false,
       {{"ff9ee1c976a12b87851635ce8991ac4ad607675b", 32768, "pc98bank7.bin", kFromMachine}}},
      {"pc98.as.rom",
       "PC-9821As's ROM (mvs0100-1.bin)",
       false,
       {{"8c481dd0608d6c27235bc88bd77e345628dc28a1", 524288, "mvs0100-1.bin"}}},
      {"pc98.ce2.itf",
       "PC-9821Ce2's start-up ROM (itf_ce2.rom)",
       false,
       {{"9bca7d5116788776ed0f297bccb4dfc485379b41", 32768, "itf_ce2.rom", kFromMachine}}},
      {"pc98.ce2.bios",
       "PC-9821Ce2's BIOS (bios_ce2.rom)",
       false,
       {{"910fae6763c0cd59b3957b6cde479c72e21f33c1", 98304, "bios_ce2.rom", kFromMachine}}},
      {"pc98.ce2.ide",
       "PC-9821's IDE BIOS (d8000.rom)",
       false,
       {{"d0dead41c5b763008a4d777aedddce651eb6dcbb", 32768, "d8000.rom", kFromMachine}}},
      {"pc98.sound26",
       "PC-9801-26's sound BIOS (sound.rom)",
       false,
       {{"e09c54152c8093e1724842c711aed6417169db23", 16384, "sound.rom"}}},
      {"pc98.sound26k-even",
       "PC-9801-26K's sound BIOS, even half (26k_wyka01_00.bin)",
       false,
       {{"f3cdef94e9fee116cf4a9b54881e77c6cd903815", 8192, "26k_wyka01_00.bin"}}},
      {"pc98.sound26k-odd",
       "PC-9801-26K's sound BIOS, odd half (26k_wyka02_00.bin)",
       false,
       {{"5d47edae49aad591f139d5599fe04b61aefd5ecd", 8192, "26k_wyka02_00.bin"}}},
      // MAME marks both as bad dumps, though they are of the right size and start as they should.
      {"pc98.sound86",
       "PC-9801-86's sound BIOS (sound_rx.rom)",
       false,
       {{"d5dbc4fea3b8367024d363f5351baecd6adcd8ef", 16384, "sound_rx.rom", kFromMachine}}},
      {"pc98.speakboard-even",
       "Speak Board's sound BIOS, even half (spb lh5764 ic22_green.bin)",
       false,
       {{"3def9ee386ab6c31436888261bded042cd64a0eb", 8192, "spb lh5764 ic22_green.bin", kFromMachine}}},
      {"pc98.speakboard-odd",
       "Speak Board's sound BIOS, odd half (spb lh5764 ic21_pink.bin)",
       false,
       {{"ae88e45d411bf5de1cb42689b12b6fca0146c586", 8192, "spb lh5764 ic21_pink.bin", kFromMachine}}},
      {"pc98.rhythm",
       "YM2608's rhythm ROM (ym2608_ym2608_adpcm_rom.bin)",
       false,
       {{"50b6c3e288eaa12ad275d4f323267bb72b0445df", 8192, "ym2608_ym2608_adpcm_rom.bin"}}},
  });
  return kFiles;
}

RomSet load_roms(const Machine& machine, SoundKind sound, const emu::CoreCreateParams& params) {
  RomSet roms;
  roms.characters = load(params, "pc98.characters", 0x2000);
  roms.kanji = interleave(load(params, "pc98.kanji-even", 0x20000), load(params, "pc98.kanji-odd", 0x20000));
  const auto extra = load(params, "pc98.kanji-extra", 0x8000);
  // One ROM on both halves of the bus, A14 choosing which.
  const auto rest = interleave(std::span(extra).first(0x4000), std::span(extra).last(0x4000));
  roms.kanji.insert(roms.kanji.end(), rest.begin(), rest.end());

  if (machine.model == "ce2") {
    roms.itf = load(params, "pc98.ce2.itf", 0x8000);
    roms.bios = load(params, "pc98.ce2.bios", 0x18000);
    // The rest of the file is other machines' set-up and what was behind it.
    roms.disk = load(params, "pc98.ce2.ide", 0x8000);
    roms.disk.resize(0x2000);
    roms.disk_at = 0xD8000;
  } else if (machine.hard_disks != HardDiskBus::None) {
    take_whole_rom(roms, whole_rom(machine, params), machine);
  } else if (machine.has_itf) {
    roms.itf = load(params, "pc98.ux.itf", 0x8000);
    roms.bios = load(params, "pc98.ux.bios", 0x18000);
  } else {
    roms.bios = vm_bios(params);
  }

  // The boards work without their ROMs, which are only for BASIC.
  const auto pair = [&](const char* even_id, const char* odd_id) {
    const auto even = find(params, even_id, 0x2000);
    const auto odd = find(params, odd_id, 0x2000);
    return even.empty() || odd.empty() ? std::vector<std::uint8_t>{} : interleave(even, odd);
  };
  switch (sound) {
  case SoundKind::None:
    break;
  case SoundKind::k26K:
    roms.sound = machine.processor == Processor::V30 ? find(params, "pc98.sound26", 0x4000)
                                                     : pair("pc98.sound26k-even", "pc98.sound26k-odd");
    break;
  case SoundKind::k86:
    roms.sound = find(params, "pc98.sound86", 0x4000);
    break;
  case SoundKind::SpeakBoard:
    roms.sound = pair("pc98.speakboard-even", "pc98.speakboard-odd");
    break;
  }
  if (sound == SoundKind::k86 || sound == SoundKind::SpeakBoard) {
    roms.rhythm = find(params, "pc98.rhythm", 0x2000);
  }
  return roms;
}

} // namespace vitrine::cores::pc98
