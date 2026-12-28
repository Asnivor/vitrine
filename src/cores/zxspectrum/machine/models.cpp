// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/ (ZXSpectrum16K, ZXSpectrum48K,
//               ZXSpectrum128K, ZXSpectrum128KPlus2, ZXSpectrum128KPlus2a, ZXSpectrum128KPlus3, Pentagon128K)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/atm_turbo.h"
#include "cores/zxspectrum/machine/clones.h"
#include "cores/zxspectrum/machine/cobra.h"
#include "cores/zxspectrum/machine/elwro.h"
#include "cores/zxspectrum/machine/hc.h"
#include "cores/zxspectrum/machine/kay.h"
#include "cores/zxspectrum/machine/leningrad.h"
#include "cores/zxspectrum/machine/pevm_byte.h"
#include "cores/zxspectrum/machine/profi.h"
#include "cores/zxspectrum/machine/hobbit.h"
#include "cores/zxspectrum/machine/net_random.h"
#include "cores/zxspectrum/machine/spectrum_base.h"
#include "cores/zxspectrum/machine/timex.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::zx {

namespace {

void copy_rom(std::span<const std::uint8_t> src, std::size_t bank_index, std::array<std::uint8_t, 0x4000>& dst) {
  const std::size_t at = bank_index * 0x4000;
  if (at < src.size()) {
    std::copy_n(src.begin() + static_cast<std::ptrdiff_t>(at), std::min<std::size_t>(0x4000, src.size() - at), dst.begin());
  }
}

// ======================================================================================
// 16K / 48K: no paging. 0000 ROM, 4000 bank 0 (screen), 8000 bank 1, C000 bank 2.
// ======================================================================================
class Zx48 final : public SpectrumBase {
public:
  explicit Zx48(const MachineConfig& c) : SpectrumBase(c), is16_(c.type == MachineType::ZX16) {}

  void init_rom(std::span<const std::uint8_t> r) override {
    copy_rom(r, 0, rom[0]);
    rebuild_memory_map();
  }

  std::uint8_t read_bus(std::uint16_t addr) override {
    const int page = addr >> 14;
    const int index = addr & 0x3FFF;
    switch (page) {
    case 0: return rom[0][static_cast<std::size_t>(index)];
    case 1: return ram[0][static_cast<std::size_t>(index)];
    case 2: return is16_ ? 0xFF : ram[1][static_cast<std::size_t>(index)];
    default: return is16_ ? 0xFF : ram[2][static_cast<std::size_t>(index)];
    }
  }
  void write_bus(std::uint16_t addr, std::uint8_t v) override {
    const int page = addr >> 14;
    const int index = addr & 0x3FFF;
    if (page == 1) {
      ram[0][static_cast<std::size_t>(index)] = v;
    } else if (!is16_ && page == 2) {
      ram[1][static_cast<std::size_t>(index)] = v;
    } else if (!is16_ && page == 3) {
      ram[2][static_cast<std::size_t>(index)] = v;
    }
  }
  bool is_contended(std::uint16_t addr) const override { return (addr & 0xC000) == 0x4000; }
  bool contended_bank_paged() const override { return false; }
  bool is_in_48k_mode() const override { return true; }

  void rebuild_memory_map() override {
    SpectrumBase::rebuild_memory_map();
    if (!is16_) {  // the 16K has no map: its upper 32K reads &FF
      read_map_ = {rom[0].data(), ram[0].data(), ram[1].data(), ram[2].data()};
      write_map_ = {nullptr, ram[0].data(), ram[1].data(), ram[2].data()};
      write_map_valid_ = true;
    }
  }

  void hard_reset() override {
    SpectrumBase::hard_reset();
    // ZXHawk fills the screen with the same "random" bytes every power-on.
    NetRandom rn(4);
    for (std::size_t d = 0; d < 6912; ++d) {
      ram[0][d] = static_cast<std::uint8_t>(rn.next(255));
    }
  }

  std::uint8_t read_port(std::uint16_t port) override {
    if (std::uint8_t m = 0; kempston_mouse_read(port, m)) [[unlikely]] {
      return m;
    }
    if (std::uint8_t f = 0; fuller_read(port, f)) [[unlikely]] {
      return f;
    }
    if (std::uint8_t v = 0; ay_interface_read(port, v)) [[unlikely]] {
      return v;
    }
    int result = 0xFF;
    if ((port & 0xFF) == 0x1F) {
      input_read_ = true;
      if (const auto* j = kempston()) {
        return static_cast<std::uint8_t>(j->line());
      }
    } else if ((port & 0x0001) == 0) {
      (void)keyboard_.read_port(port, result);
      input_read_ = true;
      (void)tape_->read_port(port, result);
    } else {
      ula_->read_floating_bus(static_cast<int>(current_frame_cycle()), result, port);
    }
    return static_cast<std::uint8_t>(result);
  }

  void write_port(std::uint16_t port, std::uint8_t value) override {
    (void)ay_interface_write(port, value);  // (its ports are odd: the ULA doesn't see them)
    if ((port & 0x0001) != 0) {
      return;
    }
    last_fe = value;
    last_ula_out_byte = value;
    ula_out(port, value);
  }

private:
  bool is16_;
};

// ======================================================================================
// 128K / +2: port &7FFD (A15 = 0, A1 = 0) pages bank 0-7 at C000, the screen (5 or 7) and the ROM.
// ======================================================================================
class Zx128 : public SpectrumBase {
public:
  explicit Zx128(const MachineConfig& c) : SpectrumBase(c) {}

  void init_rom(std::span<const std::uint8_t> r) override {
    copy_rom(r, 0, rom[0]);
    copy_rom(r, 1, rom[1]);
    rebuild_memory_map();
  }

  std::uint8_t read_bus(std::uint16_t addr) override {
    const auto index = static_cast<std::size_t>(addr & 0x3FFF);
    switch (addr >> 14) {
    case 0: return rom[rom_paged == 0 ? 0 : 1][index];
    case 1: return ram[5][index];
    case 2: return ram[2][index];
    default: return ram[static_cast<std::size_t>(ram_paged)][index];
    }
  }
  void write_bus(std::uint16_t addr, std::uint8_t v) override {
    const auto index = static_cast<std::size_t>(addr & 0x3FFF);
    switch (addr >> 14) {
    case 1: ram[5][index] = v; break;
    case 2: ram[2][index] = v; break;
    case 3: ram[static_cast<std::size_t>(ram_paged)][index] = v; break;
    default: break;
    }
  }
  bool is_contended(std::uint16_t addr) const override {
    const int a = addr & 0xC000;
    return a == 0x4000 || (a == 0xC000 && contended_bank_paged());
  }
  bool contended_bank_paged() const override { return (ram_paged & 1) != 0; }  // banks 1, 3, 5, 7
  std::uint8_t fetch_screen_memory(std::uint16_t addr) override {
    return ram[shadow_paged ? 7 : 5][addr & 0x3FFF];
  }
  std::size_t snow_bank_for_c000() const override {
    const bool shadow = shadow_paged;
    return ram_paged == 1 || ram_paged == 3 ? (shadow ? 3 : 1) : (shadow ? 7 : 5);
  }
  void rebuild_memory_map() override {
    SpectrumBase::rebuild_memory_map();
    read_map_ = {rom[rom_paged == 0 ? 0 : 1].data(), ram[5].data(), ram[2].data(), ram[static_cast<std::size_t>(ram_paged)].data()};
    write_map_ = {nullptr, ram[5].data(), ram[2].data(), ram[static_cast<std::size_t>(ram_paged)].data()};
    write_map_valid_ = true;
  }

  std::uint8_t read_port(std::uint16_t port) override {
    if (std::uint8_t m = 0; kempston_mouse_read(port, m)) [[unlikely]] {
      return m;
    }
    if (std::uint8_t f = 0; fuller_read(port, f)) [[unlikely]] {
      return f;
    }
    int result = 0xFF;
    // Reading &7FFD (or &3FFD) is a write of the floating bus to it.
    if (port == 0x3FFD || port == 0x7FFD) {
      ula_->read_floating_bus(static_cast<int>(current_frame_cycle()), result, port);
      write_port(port, static_cast<std::uint8_t>(result));
      return static_cast<std::uint8_t>(result);
    }
    if (ay_read_port(port, result)) {
      return static_cast<std::uint8_t>(result);
    }
    bool addressed = true;
    if ((port & 0xFF) == 0x1F) {
      input_read_ = true;
      if (const auto* j = kempston()) {
        return static_cast<std::uint8_t>(j->line());
      }
    } else if (keyboard_.read_port(port, result)) {
      input_read_ = true;
      (void)tape_->read_port(port, result);
    } else {
      addressed = false;
    }
    if (!addressed) {
      ula_->read_floating_bus(static_cast<int>(current_frame_cycle()), result, port);
    }
    return static_cast<std::uint8_t>(result);
  }

  void write_port(std::uint16_t port, std::uint8_t value) override {
    (void)ay_write_port(port, value);
    if ((port & 0x0002) == 0 && (port & 0x8000) == 0) {
      last_7ffd = value;
      if (!paging_disabled) {
        ram_paged = value & 0x07;
        shadow_paged = (value & 0x08) != 0;
        rom_paged = (value & 0x10) != 0 ? 1 : 0;
        paging_disabled = (value & 0x20) != 0;
        rebuild_memory_map();
      }
    }
    if ((port & 0x0001) == 0) {
      last_fe = value;
      last_ula_out_byte = value;
      ula_out(port, value);
    }
  }
};

// ======================================================================================
// +2A / +3: four ROMs, &7FFD as the 128 (A1 = 0, A14 = 1, A15 = 0) with bit 4 the ROM's low bit,
// and &1FFD (A1 = 0, A12 = 1, A13-15 = 0): ROM high bit, the special all-RAM configurations, the
// disk motor and the printer strobe.
// ======================================================================================
class ZxPlus2a final : public SpectrumBase {
public:
  explicit ZxPlus2a(const MachineConfig& c) : SpectrumBase(c), plus3_(c.type == MachineType::ZX128Plus3) {}

  void init_rom(std::span<const std::uint8_t> r) override {
    for (std::size_t i = 0; i < 4; ++i) {
      copy_rom(r, i, rom[i]);
    }
    rebuild_memory_map();
  }

  [[nodiscard]] int rom_selected() const { return (rom_low ? 1 : 0) | (rom_high ? 2 : 0); }

  // The bank at each page in a special configuration (the +3 manual's table).
  [[nodiscard]] std::size_t special_bank(int page) const {
    static constexpr int kMap[4][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {4, 5, 6, 3}, {4, 7, 6, 3}};
    return static_cast<std::size_t>(kMap[paging_configuration][page]);
  }

  // ZXHawk reads bank 0 at &8000 in configuration 0, while writing bank 2 there; the hardware (and
  // the table above) has bank 2, so it is read from bank 2 here.
  std::uint8_t read_bus(std::uint16_t addr) override {
    const int page = addr >> 14;
    const auto index = static_cast<std::size_t>(addr & 0x3FFF);
    if (special_paging_mode) {
      return ram[special_bank(page)][index];
    }
    switch (page) {
    case 0: return rom[static_cast<std::size_t>(rom_selected())][index];
    case 1: return ram[5][index];
    case 2: return ram[2][index];
    default: return ram[static_cast<std::size_t>(ram_paged)][index];
    }
  }
  void write_bus(std::uint16_t addr, std::uint8_t v) override {
    const int page = addr >> 14;
    const auto index = static_cast<std::size_t>(addr & 0x3FFF);
    if (special_paging_mode) {
      ram[special_bank(page)][index] = v;
      return;
    }
    switch (page) {
    case 1: ram[5][index] = v; break;
    case 2: ram[2][index] = v; break;
    case 3: ram[static_cast<std::size_t>(ram_paged)][index] = v; break;
    default: break;
    }
  }
  // Reads remember the last byte read from contended memory: the +2A/+3 floating bus shows it.
  std::uint8_t read_memory(std::uint16_t addr) override {
    const auto data = read_bus(addr);
    if (next_mem_read_contended) {
      last_contended_read_byte = data;
      next_mem_read_contended = false;
    }
    return data;
  }
  bool is_contended(std::uint16_t addr) const override {
    const int a = addr & 0xC000;
    return a == 0x4000 || (a == 0xC000 && contended_bank_paged());
  }
  bool contended_bank_paged() const override { return ram_paged >= 4; }  // banks 4-7
  std::uint8_t fetch_screen_memory(std::uint16_t addr) override {
    return ram[shadow_paged ? 7 : 5][addr & 0x3FFF];
  }
  // No fast map: reads go through read_memory for the contended-byte latch (as ZXHawk).

  std::uint8_t read_port(std::uint16_t port) override {
    if (std::uint8_t m = 0; kempston_mouse_read(port, m)) [[unlikely]] {
      return m;
    }
    if (std::uint8_t f = 0; fuller_read(port, f)) [[unlikely]] {
      return f;
    }
    if (config_.printer && (port & 0xF002) == 0) {
      return 0x00;  // the Centronics port: BUSY (bit 0) low, never busy (as Fuse)
    }
    int result = 0xFF;
    if (ay_read_port(port, result)) {
      return static_cast<std::uint8_t>(result);
    }
    bool addressed = true;
    if ((port & 0xFF) == 0x1F) {
      input_read_ = true;
      if (const auto* j = kempston()) {
        return static_cast<std::uint8_t>(j->line());
      }
    } else if (plus3_ && disk_->read_port(port, result)) {
      return static_cast<std::uint8_t>(result);
    } else if (keyboard_.read_port(port, result)) {
      input_read_ = true;
      (void)tape_->read_port(port, result);
    } else {
      addressed = false;
    }
    if (!addressed) {
      ula_->read_floating_bus(static_cast<int>(current_frame_cycle()), result, port);
    }
    return static_cast<std::uint8_t>(result);
  }

  void write_port(std::uint16_t port, std::uint8_t value) override {
    if (plus3_) {
      if (port == 0x7FFD) {
        last_7ffd = value;
      } else if (port == 0x1FFD) {
        last_1ffd = value;
      } else if ((port & 0x01) == 0) {
        last_fe = value;
      }
    }
    (void)ay_write_port(port, value);
    if (plus3_) {
      (void)disk_->write_port(port, value);
    }
    if ((port & 0x0002) == 0 && (port & 0x8000) == 0 && (port & 0x4000) != 0) {
      if (!plus3_) {
        last_7ffd = value;
      }
      if (!paging_disabled) {
        ram_paged = value & 0x07;
        shadow_paged = (value & 0x08) != 0;
        paging_disabled = (value & 0x20) != 0;
        rom_low = (value & 0x10) != 0;
        rebuild_memory_map();
      }
    }
    if ((port & 0x0002) == 0 && (port & 0x1000) != 0 && (port & 0xE000) == 0) {
      if (!plus3_) {
        last_1ffd = value;
      }
      if (!paging_disabled) {
        if ((value & 0x01) == 0) {
          rom_high = (value & 0x04) != 0;
          special_paging_mode = false;
        } else {
          paging_configuration = (value >> 1) & 0x03;
          special_paging_mode = true;
        }
        rebuild_memory_map();
      }
      // the Centronics strobe (inverted onto /STROBE): ROM 1 &20AC toggles bit 4 until it is set, so each byte
      // ends with it rising, and the next paging write clears it; the printer takes the data latch as it rises
      const bool strobe = (value & 0x10) != 0;
      if (config_.printer && !printer_port_strobe && strobe && printed_.size() < kPrintedRoom) {
        printed_.push_back(printer_data);
      }
      printer_port_strobe = strobe;
    }
    if ((port & 0xF002) == 0) {
      printer_data = value;  // &0FFD: the Centronics data
    }
    if ((port & 0x0001) == 0) {
      if (!plus3_) {
        last_fe = value;
      }
      ula_out(port, value);
    }
    last_ula_out_byte = value;
  }

private:
  bool plus3_;
};

// ======================================================================================
// Pentagon 128: the 128's paging, no contention, and the Beta 128 with TR-DOS paged in
// automatically when the CPU executes in &3D00-&3DFF with the 48 BASIC ROM selected.
// ======================================================================================
class Pentagon final : public SpectrumBase {
public:
  explicit Pentagon(const MachineConfig& c) : SpectrumBase(c) {}

  // The image is three 16K banks: 128K editor, 48K BASIC, TR-DOS.
  void init_rom(std::span<const std::uint8_t> r) override {
    copy_rom(r, 0, rom[0]);
    copy_rom(r, 1, rom[1]);
    copy_rom(r, 2, rom[2]);
    trdos_paged = dos_at_reset();
    rebuild_memory_map();
  }
  // /RESET sets the Beta interface's DOS flip-flop: the Pentagon starts in TR-DOS, which sets itself up and goes on
  // to the 128 ROM (as Fuse's Pentagon does; TR-DOS 5.0x and 6.04 alike reach the 128 menu)
  [[nodiscard]] bool dos_at_reset() const override { return true; }

  std::uint8_t read_bus(std::uint16_t addr) override {
    const auto index = static_cast<std::size_t>(addr & 0x3FFF);
    switch (addr >> 14) {
    case 0: return trdos_paged ? rom[2][index] : rom[rom_paged == 0 ? 0 : 1][index];
    case 1: return ram[5][index];
    case 2: return ram[2][index];
    default: return ram[static_cast<std::size_t>(ram_paged)][index];
    }
  }
  void write_bus(std::uint16_t addr, std::uint8_t v) override {
    const auto index = static_cast<std::size_t>(addr & 0x3FFF);
    switch (addr >> 14) {
    case 1: ram[5][index] = v; break;
    case 2: ram[2][index] = v; break;
    case 3: ram[static_cast<std::size_t>(ram_paged)][index] = v; break;
    default: break;
    }
  }
  bool is_contended(std::uint16_t) const override { return false; }
  bool contended_bank_paged() const override { return false; }
  std::uint8_t fetch_screen_memory(std::uint16_t addr) override {
    return ram[shadow_paged ? 7 : 5][addr & 0x3FFF];
  }
  void on_nmi() override { trdos_paged = true; }  // the magic button: TR-DOS's &0066
  void trap_trdos(std::uint16_t addr) override {
    if (!trdos_paged) {
      if (rom_paged == 1 && addr >= 0x3D00 && addr <= 0x3DFF) {
        trdos_paged = true;
      }
    } else if (addr >= 0x4000) {
      trdos_paged = false;
    }
  }

  std::uint8_t read_port(std::uint16_t port) override {
    if (std::uint8_t m = 0; kempston_mouse_read(port, m)) [[unlikely]] {
      return m;
    }
    if (std::uint8_t f = 0; fuller_read(port, f)) [[unlikely]] {
      return f;
    }
    int result = 0xFF;
    if (trdos_paged && disk_->read_port(port, result)) {
      return static_cast<std::uint8_t>(result);
    }
    if (ay_read_port(port, result)) {
      return static_cast<std::uint8_t>(result);
    }
    bool addressed = true;
    if ((port & 0xFF) == 0x1F) {
      if (const auto* j = kempston()) {
        return static_cast<std::uint8_t>(j->line());
      }
      input_read_ = true;
    } else if (keyboard_.read_port(port, result)) {
      input_read_ = true;
      (void)tape_->read_port(port, result);
    } else {
      addressed = false;
    }
    if (!addressed) {
      ula_->read_floating_bus(static_cast<int>(current_frame_cycle()), result, port);
    }
    return static_cast<std::uint8_t>(result);
  }

  void write_port(std::uint16_t port, std::uint8_t value) override {
    if (trdos_paged && disk_->write_port(port, value)) {
      return;
    }
    (void)ay_write_port(port, value);
    if ((port & 0x0002) == 0 && (port & 0x8000) == 0) {
      last_7ffd = value;
      if (!paging_disabled) {
        ram_paged = value & 0x07;
        shadow_paged = (value & 0x08) != 0;
        rom_paged = (value & 0x10) != 0 ? 1 : 0;
        paging_disabled = (value & 0x20) != 0;
        rebuild_memory_map();
      }
    }
    if ((port & 0x0001) == 0) {
      last_fe = value;
      last_ula_out_byte = value;
      ula_out(port, value);
    }
  }
};

// ======================================================================================
// Scorpion ZS-256 (St Petersburg, 1991): the Pentagon's bus (no contention, the Beta 128 with
// TR-DOS paged in at &3D00-&3DFF from the 48 BASIC ROM) with 256K of RAM and +3-style paging. Port
// &7FFD is the 128's; port &1FFD adds:
//   bit 0  RAM page 0 at &0000 (writable) instead of a ROM
//   bit 1  ROM 2, the service monitor, instead of the ROM &7FFD selects
//   bit 4  the high bit of the RAM page at &C000 (pages 8-15)
// Both lock with &7FFD's bit 5. The image is four 16K banks: 128 editor and menu, 48 BASIC, service
// monitor, TR-DOS. Timings and port decoding as Fuse's scorpion.c and libspectrum's timings.
// ======================================================================================
class Scorpion final : public SpectrumBase {
public:
  explicit Scorpion(const MachineConfig& c) : SpectrumBase(c) { even_fetches_from_ = 0; }

  void init_rom(std::span<const std::uint8_t> r) override {
    for (std::size_t b = 0; b < 4; ++b) {
      copy_rom(r, b, rom[b]);
    }
    rebuild_memory_map();
  }
  void hard_reset() override {
    SpectrumBase::hard_reset();
    clear_high();
  }
  void soft_reset() override {
    SpectrumBase::soft_reset();
    clear_high();
  }

  std::uint8_t read_bus(std::uint16_t addr) override {
    const auto index = static_cast<std::size_t>(addr & 0x3FFF);
    switch (addr >> 14) {
    case 0:
      if (trdos_paged) {
        return rom[3][index];
      }
      if ((last_1ffd & 0x01) != 0) {
        return ram[0][index];
      }
      return rom[(last_1ffd & 0x02) != 0 ? 2 : rom_paged == 0 ? 0 : 1][index];
    case 1: return ram[5][index];
    case 2: return ram[2][index];
    default: return ram_page(page_at_c000())[index];
    }
  }
  void write_bus(std::uint16_t addr, std::uint8_t v) override {
    const auto index = static_cast<std::size_t>(addr & 0x3FFF);
    switch (addr >> 14) {
    case 0:
      if (!trdos_paged && (last_1ffd & 0x01) != 0) {
        ram[0][index] = v;
      }
      break;
    case 1: ram[5][index] = v; break;
    case 2: ram[2][index] = v; break;
    default: ram_page(page_at_c000())[index] = v; break;
    }
  }
  bool is_contended(std::uint16_t) const override { return false; }
  bool contended_bank_paged() const override { return false; }
  std::uint8_t fetch_screen_memory(std::uint16_t addr) override {
    return ram[shadow_paged ? 7 : 5][addr & 0x3FFF];
  }
  // The magic button: ROM 2 (the service monitor) paged in through &1FFD, as Fuse's z80_nmi does.
  void on_nmi() override { write_port(0x1FFD, static_cast<std::uint8_t>(last_1ffd | 0x02)); }
  // TR-DOS pages in at &3D00-&3DFF from the 48 BASIC ROM (as Fuse: any ROM but the 128 editor) and
  // out again once the CPU runs from RAM.
  void trap_trdos(std::uint16_t addr) override {
    if (!trdos_paged) {
      if (addr >= 0x3D00 && addr <= 0x3DFF && (last_1ffd & 0x01) == 0 && (rom_paged == 1 || (last_1ffd & 0x02) != 0)) {
        trdos_paged = true;
      }
    } else if (addr >= 0x4000) {
      trdos_paged = false;
    }
  }

  std::uint8_t read_port(std::uint16_t port) override {
    if (std::uint8_t m = 0; kempston_mouse_read(port, m)) [[unlikely]] {
      return m;
    }
    if (std::uint8_t f = 0; fuller_read(port, f)) [[unlikely]] {
      return f;
    }
    int result = 0xFF;
    if (beta_ports() && disk_->read_port(port, result)) {
      return static_cast<std::uint8_t>(result);
    }
    if (ay_read_port(port, result)) {
      return static_cast<std::uint8_t>(result);
    }
    if ((port & 0xFF) == 0x1F) {
      if (const auto* j = kempston()) {
        return static_cast<std::uint8_t>(j->line());
      }
      input_read_ = true;
    } else if (keyboard_.read_port(port, result)) {
      input_read_ = true;
      (void)tape_->read_port(port, result);
    }
    return static_cast<std::uint8_t>(result);  // no floating bus: an unattached port reads &FF
  }

  void write_port(std::uint16_t port, std::uint8_t value) override {
    if (beta_ports() && disk_->write_port(port, value)) {
      return;
    }
    (void)ay_write_port(port, value);
    // +3-style decoding, as Fuse's: &7FFD is A15 = 0, A14 = 1, A1 = 0; &1FFD is A15-A13 = 0, A12 = 1, A1 = 0
    if ((port & 0xC002) == 0x4000) {
      last_7ffd = value;
      if (!paging_disabled) {
        ram_paged = value & 0x07;
        shadow_paged = (value & 0x08) != 0;
        rom_paged = (value & 0x10) != 0 ? 1 : 0;
        paging_disabled = (value & 0x20) != 0;
        rebuild_memory_map();
      }
    } else if ((port & 0xF002) == 0x1000) {
      if (!paging_disabled) {
        last_1ffd = value;
        rebuild_memory_map();
      }
    }
    if ((port & 0x0001) == 0) {
      last_fe = value;
      last_ula_out_byte = value;
      ula_out(port, value);
    }
  }

private:
  [[nodiscard]] int page_at_c000() const { return ram_paged | ((last_1ffd & 0x10) != 0 ? 8 : 0); }
  // The Beta 128's ports answer only while TR-DOS is paged in (as Fuse's Scorpion)
  [[nodiscard]] bool beta_ports() const { return trdos_paged; }
  void clear_high() {
    last_1ffd = 0;
    for (auto& bank : ram_high) {
      bank.fill(0);
    }
    rebuild_memory_map();
  }
};

// ICE Felix's HC-91+, sold as the HC-128 too: the HC-91's logic, which doesn't hold the processor, with a 128's memory,
// ports and sound chip. (How long its frame is isn't written anywhere that we know of: the HC-91's is taken.)
class Hc128 final : public Zx128 {
public:
  explicit Hc128(const MachineConfig& c) : Zx128(c) {}

  bool is_contended(std::uint16_t) const override { return false; }
  bool contended_bank_paged() const override { return false; }
  std::uint8_t read_port(std::uint16_t port) override {
    // (the 128's fault, where a read of &7FFD writes to it, is its gate array's)
    return port == 0x3FFD || port == 0x7FFD ? std::uint8_t{0xFF} : Zx128::read_port(port);
  }
};

} // namespace

std::unique_ptr<SpectrumBase> make_machine(const MachineConfig& config) {
  switch (config.type) {
  case MachineType::ZX16:
  case MachineType::ZX48: return std::make_unique<Zx48>(config);
  case MachineType::ZX128:
  case MachineType::ZX128Plus2: return std::make_unique<Zx128>(config);
  case MachineType::ZX128Plus2a:
  case MachineType::ZX128Plus3: return std::make_unique<ZxPlus2a>(config);
  case MachineType::Pentagon128: return std::make_unique<Pentagon>(config);
  case MachineType::Scorpion256: return std::make_unique<Scorpion>(config);
  case MachineType::TimexTC2048:
  case MachineType::TimexTC2068:
  case MachineType::TimexTS2068: return make_timex_machine(config);
  case MachineType::TK90X:
  case MachineType::TK95:
  case MachineType::InvesPlus:
  case MachineType::DidaktikGama:
  case MachineType::DidaktikM:
  case MachineType::DidaktikKompakt: return make_clone_machine(config);
  case MachineType::Hobbit: return std::make_unique<Hobbit>(config);
  case MachineType::Elwro800: return std::make_unique<Elwro800>(config);
  case MachineType::HC85:
  case MachineType::HC90:
  case MachineType::HC91:
  case MachineType::HC2000: return std::make_unique<HcMachine>(config);
  case MachineType::Cobra: return std::make_unique<Cobra>(config);
  case MachineType::Kay1024: return std::make_unique<Kay1024>(config);
  case MachineType::Profi: return std::make_unique<Profi>(config);
  case MachineType::PevmByte: return std::make_unique<PevmByte>(config);
  case MachineType::Leningrad: return std::make_unique<Leningrad>(config);
  case MachineType::HC128: return std::make_unique<Hc128>(config);
  case MachineType::AtmTurbo1:
  case MachineType::AtmTurbo2:
  case MachineType::AtmTurbo2Plus: return make_atm_machine(config);
  }
  throw std::invalid_argument("unknown Spectrum model");
}

} // namespace vitrine::cores::zx
