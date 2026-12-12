// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::vic20 {

// What a cartridge is, as VICE's VIC20 CRT types number them (src/cartridge.h), the generic ROM 0.
enum class CartType : std::uint8_t {
  Generic = 0,
  MegaCart = 1,       // 2M of ROM in two banked halves, 32K of RAM, 8K of battery RAM (registers in I/O 3)
  BehrBonz = 2,       // 2M of ROM, its bank chosen once by a write to I/O 3 (which resets the machine)
  VicFlashPlugin = 3, // 4M of flash (an Am29F032B, A0 and A1 swapped) banked into BLK5, 32K of RAM (I/O 2)
  UltiMem = 4,        // 8M of flash (an S29GL064N) and 1M of RAM, banked into every block (registers at $9FF0)
  FinalExpansion = 5, // Final Expansion 3: 512K of flash (an Am29F040B) and 512K of RAM, in modes ($9C02, $9C03)
  Rabbit = 6,         // a 2K tape fastloader in I/O 2 and 3
  SuperExpander = 7,  // 4K of ROM at $A000, 3K of RAM at $0400
  MikroAssembler = 8, // 4K at $6000 and 4K at $A000, 3K of RAM at $0400
  WriteNow = 9,       // 8K at $A000, its next-to-last 1K also in I/O 2
};

// A cartridge in the VIC-20's expansion port: ROM in some of the 8K blocks the port decodes (BLK1 $2000, BLK2
// $4000, BLK3 $6000, BLK5 $A000; and RAM1-3 at $0400-$0FFF, I/O 2 at $9800 and I/O 3 at $9C00). A cartridge at
// $A000 with "A0CBM" at $A004 starts itself: the KERNAL's reset looks there.
//
// The files (docs/vic20.md §6):
// - a PRG-style image: its load address, then 2K, 4K, 8K or 16K (or 32K) of ROM from there;
// - a raw image (a multiple of 2K, no address): at $A000 (VICE's default), or where its name says ("-2000",
//   "[6000]", ".a0" and the like);
// - VICE's VIC20 CRT ("VIC20 CARTRIDGE "): its CHIP packets, each with its load address (the generic type), or the
//   whole ROM of one of the other types (CartType);
// - a raw image of a banked cartridge, by its size: 2M a Mega-Cart (a Behr Bonz if its name says so), 4M a Vic Flash
//   Plugin, 8M an UltiMem, 512K a Final Expansion 3 (an UltiMem if its name says so), as VICE's -cartmega,
//   -cartbb, -cartfp, -cartultimem and -cartfe take them;
// - several of the above merged into one (a zip of a cartridge's parts, through merge_parts).
// A part of less than 8K is mirrored through its block (the ROM's upper address lines aren't decoded), unless
// another part fills the rest.
//
// Plain ROM is read straight from block(); every other cartridge answers through read() and write(), which keep
// its registers, RAM and flash (Banked: banked.cpp, after VICE's src/vic20/cart).
class Cartridge {
public:
  Cartridge();
  ~Cartridge();
  Cartridge(Cartridge&&) noexcept;
  Cartridge& operator=(Cartridge&&) noexcept;

  // Throws std::runtime_error for a file that is none of these. `cpu_hz`: the machine's clock (a flash chip's
  // program and erase times are counted in it).
  [[nodiscard]] static Cartridge from_image(std::span<const std::uint8_t> image, std::string_view name,
                                            std::uint32_t cpu_hz = 1'108'405);
  // Whether the file looks like a cartridge part (by its size and address or header).
  [[nodiscard]] static bool is_part(std::span<const std::uint8_t> image, std::string_view name);
  // The parts as one VIC20 CRT, if they fit together (different blocks); empty if not.
  [[nodiscard]] static std::vector<std::uint8_t> merge_parts(std::span<const emu::NamedFile> files);

  // The ROM in the 8K block (the address >> 13), or null.
  [[nodiscard]] const std::uint8_t* block(int index) const {
    const auto& b = blocks_[static_cast<std::size_t>(index & 7)];
    return b.empty() ? nullptr : b.data();
  }
  [[nodiscard]] bool has_block(int index) const { return !blocks_[static_cast<std::size_t>(index & 7)].empty(); }
  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] std::size_t rom_bytes() const { return rom_bytes_; }
  [[nodiscard]] CartType type() const { return type_; }
  // the blocks it fills, as the cartridge panel lists them ("$A000-$BFFF", ...)
  [[nodiscard]] std::string map_text() const;
  // the type as the cartridge panel names it, and its RAM ("32K", or empty)
  [[nodiscard]] std::string type_name() const;
  [[nodiscard]] std::string ram_text() const;

  // ---- a cartridge that isn't plain ROM: read() and write() are the bus ----
  // The areas it answers on: bit 0 RAM1-3 ($0400-$0FFF), bits 1-3 BLK1-3, bit 5 BLK5, bit 6 I/O 2, bit 7 I/O 3.
  static constexpr std::uint8_t kRam123 = 0x01, kIo2 = 0x40, kIo3 = 0x80;
  [[nodiscard]] std::uint8_t areas() const { return areas_; }
  [[nodiscard]] bool on_bus() const { return banked_ != nullptr; }
  // `open`: what the bus holds when the cartridge doesn't drive it; `now`: the machine's cycle
  [[nodiscard]] std::uint8_t read(std::uint16_t address, std::uint8_t open, std::uint64_t now);
  [[nodiscard]] std::uint8_t peek(std::uint16_t address, std::uint8_t open) const;
  void write(std::uint16_t address, std::uint8_t value, std::uint64_t now);
  void power_on();
  // The RESET line: after a button (or the power), or after the cartridge's own reset (take_reset()).
  void reset();
  // A reset the cartridge has asked for (the Mega-Cart's $9E00, the Behr Bonz's bank write, the UltiMem's power
  // cycle bit): the machine resets its CPU (or cycles the power) and then calls reset().
  enum class ResetRequest : std::uint8_t { None, Cpu, Power };
  [[nodiscard]] ResetRequest take_reset();

  // The Mega-Cart's battery RAM (8K): empty for any other.
  [[nodiscard]] std::vector<std::uint8_t> battery_ram() const;
  void load_battery_ram(std::span<const std::uint8_t> data);
  // A flash cartridge written to since it went in, and its flash as a file (a raw image, as it went in).
  [[nodiscard]] bool flash_written() const;
  [[nodiscard]] std::vector<std::uint8_t> flash_image() const;

  void sync_state(emu::StateArchive& ar);

  struct Banked; // (banked.cpp)

private:
  void add(std::uint16_t address, std::span<const std::uint8_t> data);
  void finish();
  void make_banked(std::span<const std::uint8_t> rom, std::uint32_t cpu_hz);

  std::array<std::vector<std::uint8_t>, 8> blocks_;
  std::array<std::uint8_t, 8> filled_{}; // per block, which 2K quarters a part filled (bit n: the nth 2K)
  std::string name_;
  std::size_t rom_bytes_ = 0;
  CartType type_ = CartType::Generic;
  std::uint8_t areas_ = 0;
  std::unique_ptr<Banked> banked_;
};

} // namespace vitrine::cores::vic20
