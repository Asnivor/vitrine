// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ElectronFpga @ db09714341
//               by David Banks (github.com/hoglet67/ElectronFpga), src/common/ElectronULA.vhd (the
//               ULA's video timing, its clock stretching, its cassette and sound logic), GPL-3.0
// Derived from: Clock Signal by Thomas Harte (github.com/TomHarte/CLK) @ d80960d862,
//               Machines/Acorn/Electron (the palette's
//               wiring), MIT
// Derived from: MAME @ db241df3f0
//               src/mame/acorn/electron.cpp, src/devices/bus/electron/plus1.cpp and plus3.cpp by Wilbert Pol
//               and Nigel Barnes (the expansions' memory maps), and src/devices/bus/electron/cart (peg400, ap34,
//               sndexp, sndexp3, abr, aqr, cumana, mgc, click, sp64, romp144: the expansion cartridges), voxbox.cpp
//               and romboxp.cpp (the Voxbox, the sideways sockets), BSD-3-Clause

#include "cores/electron/machine.h"


#include <algorithm>
#include <array>

namespace vitrine::cores::electron {

namespace {

// The video timing, in 2 MHz ticks of the line (16 MHz pixels / 8) and lines of the field (ElectronFpga's
// constants; the VSYNC where the real ULA puts it, lines 281 to 283.5, which ElectronFpga moves up seven lines).
constexpr int kActiveTicks = 80;      // 640 pixels
constexpr int kHsyncStart = 96;       // pixel 768
constexpr int kHsyncEnd = 104;        // pixel 832
constexpr int kHalfLine = 64;         // pixel 512
constexpr int kGraphicsLines = 256, kTextLines = 250;
constexpr int kVsyncStart = 281, kVsyncEnd = 283;
constexpr int kRtcLine = 99;
constexpr int kLineTicks = 128;
// The RTC interrupt and VSYNC come two ticks (16 pixels) before the line's start, or its half: ElectronFpga's
// logic-analyser captures of a Ferranti and a Synertek ULA (timings/*/run_mode4.log, run_mode6.log: the RTC at
// 101,361 sixteenths of a microsecond from the picture's start, VSYNC at 287,728, both fields; display end at
// 261,887 in mode 4 and 255,743 in mode 6, with HSYNC as here).
constexpr int kEarly = 2;

// The ULA's interrupt status bits (&FE00).
constexpr std::uint8_t kDisplayEnd = 0x04, kRtc = 0x08, kReceiveFull = 0x10, kTransmitEmpty = 0x20,
                       kHighTone = 0x40;

// The transmitter's bit: 832 us (1,664 ticks), a quarter of it (416 ticks) a half-cycle of 2404 Hz.
constexpr int kTxBitTicks = 1664;
constexpr int kTxQuarterTicks = 416;

// Each logical colour's red, green and blue: (palette register, bit), as the ULA wires them (ElectronFpga's table;
// Clock Signal's palette groups).
struct Wire {
  std::uint8_t reg, bit;
};
constexpr std::array<std::array<Wire, 3>, 16> kPaletteWiring = {{
    {{{1, 0}, {1, 4}, {0, 4}}}, {{{7, 0}, {7, 4}, {6, 4}}}, {{{1, 1}, {1, 5}, {0, 5}}}, {{{7, 1}, {7, 5}, {6, 5}}},
    {{{3, 0}, {3, 4}, {2, 4}}}, {{{5, 0}, {5, 4}, {4, 4}}}, {{{3, 1}, {3, 5}, {2, 5}}}, {{{5, 1}, {5, 5}, {4, 5}}},
    {{{1, 2}, {0, 2}, {0, 6}}}, {{{7, 2}, {6, 2}, {6, 6}}}, {{{1, 3}, {0, 3}, {0, 7}}}, {{{7, 3}, {6, 3}, {6, 7}}},
    {{{3, 2}, {2, 2}, {2, 6}}}, {{{5, 2}, {4, 2}, {4, 6}}}, {{{3, 3}, {2, 3}, {2, 7}}}, {{{5, 3}, {4, 3}, {4, 7}}},
}};

} // namespace

// A ROM image as its 16K bank: a smaller ROM ignores the top address lines (it repeats).
std::vector<std::uint8_t> rom16(const std::vector<std::uint8_t>& src) {
  std::vector<std::uint8_t> r;
  if (src.empty()) {
    return r;
  }
  r.resize(0x4000);
  for (std::size_t i = 0; i < r.size(); ++i) {
    r[i] = src[i % src.size()];
  }
  return r;
}

std::uint8_t Link::read(std::uint16_t a) {
  if (m->mem_access_hook && !m->cpu.sync()) [[unlikely]] {
    m->mem_access_hook(a, false);
  }
  return m->read(a);
}
void Link::write(std::uint16_t a, std::uint8_t v) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(a, true);
  }
  m->write(a, v);
}

Machine::Machine(Config config)
    : link{this}, cpu(link, devices::M6502Variant::Nmos6502), monitor(devices::CrtMonitor::Profile::cub()),
      config_(std::move(config)) {
  ram.assign(0x8000, 0);
  if (config_.mrb != Mrb::None) {
    mrb_.assign(0x8000, 0);
  }
  os_ = rom16(config_.os);
  basic_ = rom16(config_.basic);
  // the OS 1.00's tape interrupt handler reads the data register here (LDY &FE04): loader acceleration needs it
  os_has_cfs_ = os_.size() == 0x4000 && os_[kCfsRead - 0xC000] == 0xAC && os_[kCfsRead - 0xC000 + 1] == 0x04 &&
                os_[kCfsRead - 0xC000 + 2] == 0xFE && os_[kCfsTaken - 0xC000] == 0x85 && os_[kCfsTaken - 0xC000 + 1] == 0xC0 &&
                os_[kCfsTaken - 0xC000 + 2] == 0xA5 && os_[kCfsTaken - 0xC000 + 3] == 0xBD;
  if (os_.empty()) {
    os_.assign(0x4000, 0xFF);
  }
  if (basic_.empty()) {
    basic_.assign(0x4000, 0xFF);
  }
  if (config_.plus1) {
    plus1_rom_ = rom16(config_.plus1_rom);
    for (std::size_t i = 0; i < config_.carts.size(); ++i) {
      auto& c = config_.carts[i];
      auto& st = cart_state_[i == 1 ? 0 : 1];  // (carts[1] is the rear socket, state 0)
      switch (c.kind) {
        case CartKind::Rom:
          if (!c.rom.empty()) {
            c.rom.resize(0x8000, 0xFF);
          }
          break;
        case CartKind::MegaGames: c.rom.resize(0x400000, 0xFF); break;
        case CartKind::Click:
          c.rom.resize(0x8000, 0xFF);
          st.ram.assign(0x8000, 0);
          break;
        case CartKind::StopPress64:
          c.rom.resize(0x8000, 0xFF);
          st.ram.assign(0x2000, 0);
          break;
        case CartKind::RomPlus144:
          c.rom.resize(0x2000, 0xFF);
          st.ram.assign(0x8000, 0);
          break;
      }
    }
  }
  if (!config_.rear_rom_lo.empty() && config_.rear != Socket::Abr) {  // (ABR's is its RAM's contents, as they are)
    config_.rear_rom_lo = rom16(config_.rear_rom_lo);
  }
  if (!config_.rear_rom_hi.empty()) {
    config_.rear_rom_hi = rom16(config_.rear_rom_hi);
  }
  switch (config_.rear) {
    case Socket::Pegasus400: rear_ram_.assign(0x800, 0); break;
    case Socket::Ap4:
    case Socket::Ap34: rear_ram_.assign(0x1000, 0); break;
    case Socket::SoundExpansion:
    case Socket::SoundExpansion3: rear_ram_.assign(0x2000, 0); break;
    case Socket::Abr:
      rear_ram_.assign(0x8000, 0xFF);
      // (its utilities, as it was sold: MAME's abr loads them into the battery RAM's first bank)
      std::copy_n(config_.rear_rom_lo.begin(), std::min<std::size_t>(config_.rear_rom_lo.size(), rear_ram_.size()),
                  rear_ram_.begin());
      break;
    case Socket::Cumana: rear_ram_.assign(0x800, 0x00); break;  // (a fresh battery: MAME's, zeroed)
    case Socket::Aqr: rear_ram_.assign(0x40000, 0); break;
    default: break;
  }
  if (config_.sideways) {
    for (std::size_t i = 0; i < 4; ++i) {
      sideways_ram_[i] = config_.sideways_roms[i].empty();
      sideways_[i] = sideways_ram_[i] ? std::vector<std::uint8_t>(0x4000, 0) : rom16(config_.sideways_roms[i]);
    }
  }
  if (has_plus3_roms()) {
    adfs_ = rom16(config_.adfs_rom);
    if (config_.plus3 == Plus3::AdfsDfs) {
      dfs_ = rom16(config_.dfs_rom);
    }
  }
  synth.set_rates(static_cast<double>(kTickHz), 48'000.0);
  if (!config_.voxbox_rom.empty()) {
    voxbox_ = std::make_unique<devices::Sp0256Clocked>(config_.voxbox_rom, 4'000'000, kTickHz);  // (16 MHz / 4)
  }
  fdc.drives = {&drives_[0], &drives_[1]};
  fdc.set_1770(true);
  if (config_.rear == Socket::Cumana) {
    fdc.set_1793(true);  // (the Cumana's FD1793 at 1 MHz)
  }
  fdc.configure_timing(kTickHz);
  printed.reserve(kPrintedRoom);
  power_on();
}

// ---- power and reset ----

void Machine::fill_power_on_ram() {
  std::fill(ram.begin(), ram.end(), std::uint8_t{0});  // a fixed pattern (deterministic)
  std::fill(mrb_.begin(), mrb_.end(), std::uint8_t{0});
  if (config_.plus3 == Plus3::AdfsDfs) {
    dfs_ = rom16(config_.dfs_rom);  // the DFS's sideways RAM, its image loaded again
  }
}

void Machine::power_on() {
  fill_power_on_ram();
  cpu.power_on();
  power_on_reset_ = true;
  clear_por_ = false;
  mode_ = 0;
  set_mode(0);
  palette_regs_.fill(0);
  update_palette();
  ula_reset();
  h_ = v_ = field_ = char_row_ = 0;
  row_addr_ = byte_addr_ = 0;
  hsync_ = vsync_ = false;
  cpu_held_ = cpu_waiting_ = false;
  ext_rom_ = 0;
  mrb_mapped_ = true;
  vdu_drivers_ = false;
  adc.reset();
  fdc.reset();
  disc_control_write(0);
  cumana_motor_ = false;
  if (voxbox_) {
    voxbox_->reset();
    voxbox_nmi_ = false;
    cpu.set_nmi(false);
  }
  for (auto& st : cart_state_) {
    st.page = st.control = 0;  // (ROMPlus-144's selection and Click's battery RAM stay)
  }
  if (config_.rear != Socket::Abr && config_.rear != Socket::Cumana) {
    std::fill(rear_ram_.begin(), rear_ram_.end(), std::uint8_t{0});
  }
  abr_locked_ = {};
  aqr_page_ = 0;
  sn_.reset(false);
  sn_latch_ = 0;
  sn_enable_ = false;
  sn_count_ = 0;
  printer_busy_ = 0;
  tx_count_ = tx_bits_ = tx_half_ = 0;
  tx_level_ = false;
  monitor.reset();
}

void Machine::ula_reset() {
  isr_ = ier_ = 0;
  screen_base_ = 0;
  data_shift_ = 0;
  page_ = 0;
  counter_ = 0;
  comms_ = 1;  // sound
  set_motor(false);
  caps_ = false;
  sound_count_ = 0;
  sound_bit_ = false;
  cin_data_ = cin_tone_ = ignore_next_ = false;
  cin_bits_ = 0;
  update_irq();
}

void Machine::set_break(bool down) {
  if (down == cpu_held_) {
    return;
  }
  cpu_held_ = down;
  if (down) {
    ula_reset();
    cpu_waiting_ = false;
  } else {
    cpu.reset_now();
  }
}

// ---- the keyboard ----

void Machine::set_key(int column, int row, bool down) {
  if (column < 0 || column >= 14 || row < 0 || row > 3) {
    return;
  }
  auto& c = key_columns_[static_cast<std::size_t>(column)];
  const auto bit = static_cast<std::uint8_t>(1 << row);
  c = down ? static_cast<std::uint8_t>(c | bit) : static_cast<std::uint8_t>(c & ~bit);
}

// A read of the keyboard's ROM page: each address line low selects its column; the keys down in the selected
// columns pull their data lines high (the ULA drives the top four low).
std::uint8_t Machine::keyboard(std::uint16_t a) const {
  std::uint8_t v = 0;
  for (int c = 0; c < 14; ++c) {
    if ((a & (1 << c)) == 0) {
      v = static_cast<std::uint8_t>(v | key_columns_[static_cast<std::size_t>(c)]);
    }
  }
  return v;
}

// ---- the ULA's registers ----

void Machine::update_irq() {
  const bool irq = (isr_ & ier_ & 0x7C) != 0;
  cpu.set_irq(irq);
}

void Machine::update_palette() {
  for (std::size_t i = 0; i < 16; ++i) {
    std::uint32_t c = 0xFF000000u;
    const auto& w = kPaletteWiring[i];
    if (((palette_regs_[w[0].reg] >> w[0].bit) & 1) != 0) c |= 0x00FF0000u;
    if (((palette_regs_[w[1].reg] >> w[1].bit) & 1) != 0) c |= 0x0000FF00u;
    if (((palette_regs_[w[2].reg] >> w[2].bit) & 1) != 0) c |= 0x000000FFu;
    palette_[i] = c;
  }
}

void Machine::set_mode(std::uint8_t control) {
  mode_ = (control >> 3) & 7;
  switch (mode_) {
  case 0: mode_base_ = 0x3000; bpp_ = 1; mode40_ = false; text_ = false; break;
  case 1: mode_base_ = 0x3000; bpp_ = 2; mode40_ = false; text_ = false; break;
  case 2: mode_base_ = 0x3000; bpp_ = 4; mode40_ = false; text_ = false; break;
  case 3: mode_base_ = 0x4000; bpp_ = 1; mode40_ = false; text_ = true; break;
  case 4: mode_base_ = 0x5800; bpp_ = 1; mode40_ = true; text_ = false; break;
  case 5: mode_base_ = 0x5800; bpp_ = 2; mode40_ = true; text_ = false; break;
  case 6: mode_base_ = 0x6000; bpp_ = 1; mode40_ = true; text_ = true; break;
  default: mode_base_ = 0x5800; bpp_ = 1; mode40_ = true; text_ = false; break;  // "mode 7" is mode 4's
  }
}

void Machine::set_motor(bool on) {
  if (on == motor_) {
    return;
  }
  motor_ = on;
  if (!on) {
    // the receiver runs only with the motor on: its state goes with it
    cin_data_ = cin_tone_ = ignore_next_ = false;
    cin_bits_ = 0;
  }
  if (config_.auto_tape) {
    if (on) {
      deck.play();
    } else {
      deck.stop(false);
    }
  }
  last_edge_ = cycles_;
}

void Machine::ula_write(int reg, std::uint8_t v) {
  switch (reg & 0x0F) {
  case 0x0: ier_ = static_cast<std::uint8_t>(v & 0x7C); update_irq(); break;
  case 0x2: screen_base_ = static_cast<std::uint16_t>((screen_base_ & 0x7E00) | ((v & 0xE0) << 1)); break;
  case 0x3: screen_base_ = static_cast<std::uint16_t>((screen_base_ & 0x01C0) | ((v & 0x3F) << 9)); break;
  case 0x4:
    data_shift_ = v;
    isr_ = static_cast<std::uint8_t>(isr_ & ~kTransmitEmpty);
    update_irq();
    break;
  case 0x5:
    if ((v & 0x40) != 0) isr_ = static_cast<std::uint8_t>(isr_ & ~kHighTone);
    if ((v & 0x20) != 0) isr_ = static_cast<std::uint8_t>(isr_ & ~kRtc);
    if ((v & 0x10) != 0) isr_ = static_cast<std::uint8_t>(isr_ & ~kDisplayEnd);
    update_irq();
    // ROMs 8-11 (the keyboard and BASIC, the ULA's own) give way only to 8-15
    if ((page_ & 0x0C) == 0x08) {
      if ((v & 0x08) != 0) page_ = static_cast<std::uint8_t>(v & 0x0F);
    } else {
      page_ = static_cast<std::uint8_t>(v & 0x0F);
    }
    // the expansions' latch: a write that clears no interrupt
    if ((v & 0xF0) == 0) {
      ext_rom_ = static_cast<std::uint8_t>(v & 0x0F);
    }
    break;
  case 0x6: counter_ = v; break;
  case 0x7: {
    control_ = v;
    caps_ = (v & 0x80) != 0;
    set_motor((v & 0x40) != 0);
    set_mode(v);
    const int comms = (v >> 1) & 3;
    if (comms != comms_) {
      comms_ = static_cast<std::uint8_t>(comms);
      if (comms != 0) {
        cin_data_ = cin_tone_ = ignore_next_ = false;
        cin_bits_ = 0;
      }
    }
    // the ULA's quirk: entering the cassette output mode raises receive full (Southern Belle relies on it)
    if (comms == 2) {
      isr_ = static_cast<std::uint8_t>(isr_ | kReceiveFull);
      update_irq();
    }
    break;
  }
  case 0x8: case 0x9: case 0xA: case 0xB: case 0xC: case 0xD: case 0xE: case 0xF:
    palette_regs_[static_cast<std::size_t>(reg & 7)] = static_cast<std::uint8_t>(~v);
    update_palette();
    break;
  default: break;
  }
}

Machine::UlaView Machine::ula() const {
  UlaView u;
  u.isr = static_cast<std::uint8_t>(0x80 | isr_ | (power_on_reset_ ? 0x02 : 0) | ((isr_ & ier_ & 0x7C) != 0 ? 1 : 0));
  u.ier = ier_;
  u.page = page_;
  u.counter = counter_;
  u.control = control_;
  u.screen_base = screen_base_;
  u.mode = mode_;
  u.comms = comms_;
  return u;
}

// ---- the bus ----

Machine::Slot Machine::slot_of(std::uint16_t a) const {
  if (a < 0x8000) {
    return mrb_ram(a) ? Slot::Rom : Slot::Ram;  // (the Master RAM Board's static RAM: at 2 MHz, never held)
  }
  if (a >= 0xFC00 && a < 0xFF00) {
    return Slot::Io;
  }
  if (a < 0xC000 && (page_ & 0x0E) == 0x08) {
    return Slot::Io;  // the keyboard, read at 1 MHz
  }
  return Slot::Rom;
}

bool Machine::external_rom_present() const {
  const int r = ext_rom_ & 0x0F;
  if (config_.plus1 && (r <= 3 || r == 12)) {
    return true;
  }
  if (has_plus3_roms() && (r == 4 || (r == 7 && !dfs_.empty()))) {
    return true;
  }
  if (config_.sideways && r >= 4 && r <= 7) {
    return true;
  }
  return r == 13 && sound_expansion();
}

// The rear socket's device on ROMs 0 and 1 (`romqa`, the latch's low bit), or ROM 13 (-1: the Plus 1's OE2): MAME's
// read() for each, with OE and OE2 as the Plus 1 drives them.
std::uint8_t Machine::rear_read(int romqa, std::size_t off) const {
  const auto rom = [&](const std::vector<std::uint8_t>& r) { return r.empty() ? std::uint8_t{0xFF} : r[off & 0x3FFF]; };
  switch (config_.rear) {
    case Socket::Pegasus400:
      if (romqa == 0) {
        return off < 0x3800 ? rom(config_.rear_rom_lo) : rear_ram_[off & 0x07FF];
      }
      return romqa == 1 ? rom(config_.rear_rom_hi) : std::uint8_t{0xFF};
    case Socket::Ap3:
    case Socket::Ap4:
    case Socket::Ap34:
      if (romqa == 0 && !rear_ram_.empty() && off >= 0x3000) {
        return rear_ram_[off & 0x0FFF];
      }
      return romqa == 0 ? rom(config_.rear_rom_lo) : romqa == 1 ? rom(config_.rear_rom_hi) : std::uint8_t{0xFF};
    case Socket::Cumana:
      if (romqa != 0) {
        return 0xFF;
      }
      return off < 0x3800 ? rom(config_.rear_rom_lo) : rear_ram_[off & 0x07FF];
    case Socket::Abr: return romqa >= 0 ? rear_ram_[(off & 0x3FFF) | (static_cast<std::size_t>(romqa) << 14)] : 0xFF;
    case Socket::Aqr: return romqa >= 0 ? rear_ram_[(off & 0x3FFF) | (static_cast<std::size_t>(aqr_page_ & 0x0F) << 14)] : 0xFF;
    case Socket::SoundExpansion:
    case Socket::SoundExpansion3:
      if (romqa >= 0) {
        return 0xFF;  // (only OE2: ROM 13)
      }
      return off < 0x2000 ? (config_.rear_rom_lo.empty() ? 0xFF : config_.rear_rom_lo[off & 0x1FFF])
                          : rear_ram_[off & 0x1FFF];
    default: return 0xFF;
  }
}

void Machine::rear_write(int romqa, std::size_t off, std::uint8_t v) {
  switch (config_.rear) {
    case Socket::Pegasus400:
      if (romqa == 0 && off >= 0x3800) {
        rear_ram_[off & 0x07FF] = v;
      }
      break;
    case Socket::Cumana:
      if (romqa == 0 && off >= 0x3800) {
        rear_ram_[off & 0x07FF] = v;
      }
      break;
    case Socket::Ap4:
    case Socket::Ap34:
      if (romqa == 0 && off >= 0x3000) {
        rear_ram_[off & 0x0FFF] = v;
      }
      break;
    case Socket::Abr:
      if (romqa >= 0 && !abr_locked_[static_cast<std::size_t>(romqa)]) {
        rear_ram_[(off & 0x3FFF) | (static_cast<std::size_t>(romqa) << 14)] = v;
      }
      break;
    case Socket::Aqr:
      if (romqa >= 0) {
        rear_ram_[(off & 0x3FFF) | (static_cast<std::size_t>(aqr_page_ & 0x0F) << 14)] = v;
      }
      break;
    case Socket::SoundExpansion:
    case Socket::SoundExpansion3:
      if (romqa < 0 && off >= 0x2000) {
        rear_ram_[off & 0x1FFF] = v;
      }
      break;
    default: break;
  }
}

std::uint8_t Machine::read_external_rom(std::uint16_t a) const {
  const int r = ext_rom_ & 0x0F;
  const std::size_t off = a & 0x3FFF;
  if (config_.plus1) {
    if (r <= 1 && config_.rear != Socket::Cartridge) {
      return rear_read(r & 1, off);
    }
    if (r == 13 && sound_expansion()) {
      return rear_read(-1, off);
    }
    if (r <= 3) {
      // SK2 (the rear socket) is ROMs 0 and 1, SK1 (the front) 2 and 3: the even one a cartridge's lower ROM
      const auto& cart = config_.carts[r <= 1 ? 1 : 0];
      if (cart.kind != CartKind::Rom) {
        return banked_read(r <= 1 ? 0 : 1, r & 1, off);
      }
      return cart.rom.empty() ? 0xFF : cart.rom[((r & 1) << 14) | off];
    }
    if (r == 12) {
      return plus1_rom_[off];
    }
  }
  if (has_plus3_roms()) {
    if (r == 4) {
      return adfs_[off];
    }
    if (r == 7 && !dfs_.empty()) {
      return dfs_[off];
    }
  }
  if (config_.sideways && r >= 4 && r <= 7) {
    return sideways_[static_cast<std::size_t>(r - 4)][off];
  }
  return 0xFF;
}

void Machine::write_external_rom(std::uint16_t a, std::uint8_t v) {
  // ACP's 1770 DFS keeps its workspace in its own bank (&B700 up): it runs from sideways RAM, the image loaded there
  if (has_plus3_roms() && (ext_rom_ & 0x0F) == 7 && !dfs_.empty()) {
    dfs_[a & 0x3FFF] = v;
  } else if (const int r = ext_rom_ & 0x0F; config_.sideways && r >= 4 && r <= 7 && sideways_ram_[static_cast<std::size_t>(r - 4)] &&
                                             !(has_plus3_roms() && r == 4)) {
    sideways_[static_cast<std::size_t>(r - 4)][a & 0x3FFF] = v;  // (a socket without a ROM: sideways RAM)
  }
  if (config_.plus1) {
    const int r = ext_rom_ & 0x0F;
    if (r <= 1 && config_.rear != Socket::Cartridge) {
      rear_write(r & 1, a & 0x3FFF, v);
    } else if (r == 13 && sound_expansion()) {
      rear_write(-1, a & 0x3FFF, v);
    } else if (r <= 3 && config_.carts[r <= 1 ? 1 : 0].kind != CartKind::Rom) {
      banked_write(r <= 1 ? 0 : 1, r & 1, a & 0x3FFF, v);
    }
  }
}

// ---- the banked cartridges (CartKind; MAME's bus/electron/cart) ----

std::uint8_t Machine::banked_read(int s, int romqa, std::size_t off) const {
  const auto& c = socket_cart(s);
  const auto& st = cart_state_[static_cast<std::size_t>(s)];
  off &= 0x3FFF;
  switch (c.kind) {
    case CartKind::MegaGames: {
      const std::size_t half = (st.control & 4) != 0 ? (st.control >> 1) & 1 : (romqa == 0 ? 1 : 0);
      return c.rom[off | (static_cast<std::size_t>(st.page & 0x7F) << 14) | (half << 21)];
    }
    case CartKind::Click:
      if (off < 0x2000) {
        return c.rom[(st.page & 3) * 0x2000u + off];
      }
      return st.ram[((st.page >> 2) & 3) * 0x2000u + (off & 0x1FFF)];
    case CartKind::StopPress64:
      if (romqa == 0) {
        return c.rom[((static_cast<std::size_t>(st.page) << 14) | off) & (c.rom.size() - 1)];
      }
      return st.ram[off & 0x1FFF];
    case CartKind::RomPlus144:
      if (romqa != 0) {
        return (st.rom_select & 7) == 0 ? st.ram[off] : std::uint8_t{0xFF};  // (its ROM sockets are empty)
      }
      return (st.rom_select & 0x0F) == 8 ? st.ram[0x4000 | off] : c.rom[off & 0x1FFF];
    default: return 0xFF;
  }
}

void Machine::banked_touch(int s, int romqa, std::size_t off) {
  auto& st = cart_state_[static_cast<std::size_t>(s)];
  if (socket_cart(s).kind == CartKind::RomPlus144 && romqa == 0 && (off & 0x3F00) == 0x3F00) {
    st.rom_latch = static_cast<std::uint8_t>(off & 0x0F);  // (a ROM chosen: a read, then a write to match)
  }
}

void Machine::banked_write(int s, int romqa, std::size_t off, std::uint8_t v) {
  auto& c = socket_cart(s);
  auto& st = cart_state_[static_cast<std::size_t>(s)];
  off &= 0x3FFF;
  switch (c.kind) {
    case CartKind::MegaGames: {
      const std::size_t half = (st.control & 4) != 0 ? (st.control >> 1) & 1 : (romqa == 0 ? 1 : 0);
      c.rom[off | (static_cast<std::size_t>(st.page & 0x7F) << 14) | (half << 21)] = v;
      break;
    }
    case CartKind::Click:
      if (off >= 0x2000) {
        st.ram[((st.page >> 2) & 3) * 0x2000u + (off & 0x1FFF)] = v;
      }
      break;
    case CartKind::StopPress64:
      if (romqa == 1) {
        st.ram[off & 0x1FFF] = v;
      }
      break;
    case CartKind::RomPlus144:
      if (romqa != 0) {
        if ((st.rom_select & 7) == 0) {
          st.ram[off] = v;
        }
      } else {
        if ((st.rom_select & 0x0F) == 8) {
          st.ram[0x4000 | off] = v;
        }
        // the upper RAM can't be deselected (it protects *RSUBSTITUTE)
        if ((off & 0x3F00) == 0x3F00 && st.rom_latch == (off & 0x0F) && st.rom_select != 8) {
          st.rom_select = st.rom_latch;
        }
      }
      break;
    default: break;
  }
}

void Machine::banked_fred_write(std::uint16_t a, std::uint8_t v) {
  for (int s = 0; s < 2; ++s) {
    auto& st = cart_state_[static_cast<std::size_t>(s)];
    switch (socket_cart(s).kind) {
      case CartKind::MegaGames:
        if (a == 0xFC00) {
          st.page = v & 0x7F;
        } else if (a == 0xFC08) {
          st.control = v & 0x07;
        }
        break;
      case CartKind::Click:
        if (a == 0xFCF8) {
          st.rtc.set_address(v);
        } else if (a == 0xFCF9) {
          st.rtc.write(v);
        } else if (a == 0xFCFC) {
          st.page = v;
        }
        break;
      case CartKind::StopPress64:
        if (a == 0xFCFA) {
          st.page = v;
        }
        break;
      default: break;
    }
  }
}

bool Machine::banked_fred_read(std::uint16_t a, std::uint8_t& v) {
  bool driven = false;
  for (int s = 0; s < 2; ++s) {
    auto& st = cart_state_[static_cast<std::size_t>(s)];
    switch (socket_cart(s).kind) {
      case CartKind::Click:
        if (a == 0xFCF9) {
          v &= st.rtc.read();
          driven = true;
        } else if (a == 0xFCFC) {
          v &= st.page;
          driven = true;
        }
        break;
      case CartKind::StopPress64:
        if (a == 0xFCFA) {
          v &= st.page;
          driven = true;
        }
        break;
      default: break;
    }
  }
  return driven;
}

std::uint8_t Machine::read_fred(std::uint16_t a) {
  std::uint8_t v = 0xFF;
  bool driven = false;
  if (config_.plus1) {
    if (a == 0xFC70) {
      input_read = true;
      v = adc.read();
      driven = true;
    } else if (a == 0xFC72) {
      // b7 the printer's BUSY, b6 the ADC's end of conversion (low), b5 and b4 the fire buttons (low)
      input_read = true;
      const bool busy = !config_.printer || printer_busy_ > 0;
      v = static_cast<std::uint8_t>((busy ? 0x80 : 0) | (adc.ready() ? 0 : 0x40) | (~(joystick_fire << 4) & 0x30) | 0x0F);
      driven = true;
    }
  }
  if (config_.first_byte && a == 0xFCC0) {
    // the First Byte interface: an Atari-style joystick, active low: up, down, left, right, fire in bits 0-4
    input_read = true;
    v = static_cast<std::uint8_t>(v & ~(digital_joystick & 0x1F));
    driven = true;
  }
  if (fdc_at_fcc()) {
    if (a == 0xFCC0) {
      driven = true;  // (the control latch can't be read: the bus's pull-ups)
    } else if (a >= 0xFCC4 && a < 0xFCC8) {
      v = fdc.read(a & 3);
      driven = true;
    }
  }
  if (config_.plus1 && banked_fred_read(a, v)) {
    driven = true;
  }
  if (config_.rear == Socket::Cumana && config_.plus1) {
    if (a >= 0xFC90 && a < 0xFC94) {
      v = fdc.read(a & 3);
      driven = true;
    } else if (a >= 0xFC9C && a < 0xFCA0) {
      v = rtc_.read();
      driven = true;
    }
  }
  return driven ? v : 0xFC;  // nothing answers: the bus keeps the address's high byte
}

void Machine::write_fred(std::uint16_t a, std::uint8_t v) {
  if (a == 0xFC7F && config_.mrb != Mrb::None) {
    mrb_mapped_ = (v & 0x80) == 0;  // the Master RAM Board's switch, as the OS 3.00 sets it
  }
  if (config_.plus1) {
    switch (config_.rear) {
      case Socket::Abr:
        if (a >= 0xFCDC && a <= 0xFCDF) {
          abr_locked_[(a >> 1) & 1] = (a & 1) != 0;  // &FCDC/&FCDD bank 0, &FCDE/&FCDF bank 1: off, on
        }
        break;
      case Socket::Aqr:
        if (a == 0xFCFC) {
          aqr_page_ = v;
        }
        break;
      case Socket::SoundExpansion:
      case Socket::SoundExpansion3: {
        const std::uint16_t base = config_.rear == Socket::SoundExpansion ? 0xFC84 : 0xFC98;
        if (a == base) {
          sn_latch_ = v;
        } else if (a == base + 1) {
          if ((v & 1) != 0 && !sn_enable_) {
            sn_.write_byte(sn_latch_);
          }
          sn_enable_ = (v & 1) != 0;
        }
        break;
      }
      default: break;
    }
    if (a == 0xFC70) {
      adc.write(v);
    } else if (a == 0xFC71) {
      printer_data_ = v;
      if (config_.printer && printer_busy_ == 0) {
        if (printed.size() < kPrintedRoom) {
          printed.push_back(v);
        }
        printer_busy_ = 10;  // BUSY for ten microseconds after the strobe
      }
    }
  }
  if (fdc_at_fcc()) {
    if (a == 0xFCC0) {
      disc_control_write(v);
    } else if (a >= 0xFCC4 && a < 0xFCC8) {
      fdc.write(a & 3, v);
    }
  }
  if (config_.plus1) {
    banked_fred_write(a, v);
  }
  if (config_.rear == Socket::Cumana && config_.plus1) {
    if (a >= 0xFC90 && a < 0xFC94) {
      fdc.write(a & 3, v);
    } else if (a >= 0xFC94 && a < 0xFC98) {
      disc_control_write(v);
    } else if (a >= 0xFC98 && a < 0xFC9C) {
      rtc_.set_address(v);
    } else if (a >= 0xFC9C && a < 0xFCA0) {
      rtc_.write(v);
    }
  }
}

std::uint8_t Machine::read(std::uint16_t a) {
  if (fast_forward_after_bd_ && a == 0xBD && cpu.instruction_pc() == kCfsTaken + 2) [[unlikely]] {
    // the header's byte taken: the next at the next instruction, but for the header's last bytes (the filename to
    // its zero, then 17 bytes, then the CRC): after them the OS readies the block's load in the tape's own time
    fast_forward_after_bd_ = false;
    ++header_bytes_;
    if (header_end_ == 0 && ram[0xBD] == 0) {
      header_end_ = header_bytes_ + 17;
    }
    fast_forward_now_ = header_end_ == 0 || header_bytes_ + 1 < header_end_;
  }
  if (a < 0x8000) {
    if (config_.mrb != Mrb::None) [[unlikely]] {
      if (cpu.sync()) {
        vdu_drivers_ = (a & 0xE000) == 0xC000;
      }
      if (mrb_ram(a)) {
        return mrb_[a];
      }
    }
    return ram[a];
  }
  if (config_.mrb != Mrb::None && cpu.sync()) [[unlikely]] {
    vdu_drivers_ = (a & 0xE000) == 0xC000;  // the OS's VDU drivers, &C000-&DFFF, see the screen
  }
  if (a < 0xC000) {
    switch (page_ & 0x0E) {
    case 0x08: input_read = true; return keyboard(a);
    case 0x0A: return basic_[a & 0x3FFF];
    default:
      if (const int r = ext_rom_ & 0x0F; config_.plus1 && r <= 3 && config_.carts[r <= 1 ? 1 : 0].kind != CartKind::Rom &&
                                         !(r <= 1 && config_.rear != Socket::Cartridge)) [[unlikely]] {
        const auto v = read_external_rom(a);
        banked_touch(r <= 1 ? 0 : 1, r & 1, a & 0x3FFF);
        return v;
      }
      return read_external_rom(a);
    }
  }
  if (a >= 0xFC00 && a < 0xFF00) {
    if (a < 0xFD00) {
      return read_fred(a);
    }
    if (a < 0xFE00) {
      return 0xFD;  // JIM: nothing fitted
    }
    switch (a & 0x0F) {
    case 0x0: {
      const auto v = static_cast<std::uint8_t>(0x80 | isr_ | (power_on_reset_ ? 0x02 : 0) |
                                               ((isr_ & ier_ & 0x7C) != 0 ? 1 : 0));
      power_on_reset_ = false;
      return v;
    }
    case 0x4: {
      const std::uint8_t v = data_shift_;
      isr_ = static_cast<std::uint8_t>(isr_ & ~kReceiveFull);
      update_irq();
      if (accelerating() && os_has_cfs_ && cpu.instruction_pc() == kCfsRead) [[unlikely]] {
        fast_forward_pending_ = true;  // the OS's handler took the byte: its next event once the handler is done
        fast_forward_stack_ = cpu.S;
      }
      return v;
    }
    default: return 0xFE;  // the ULA's write-only registers (an Issue 6 ULA's value)
    }
  }
  return os_[a & 0x3FFF];
}

void Machine::write(std::uint16_t a, std::uint8_t v) {
  if ((a == 0xC0 || a == 0xC2) && accelerating() && os_has_cfs_) [[unlikely]] {
    // the foreground took the header's byte (&F7EE clears &C0), or (re)started the search (&C2 = 1 or 2): the tape
    // runs on to its next event at the next instruction (between the leader's tone and the sync byte, the gaps)
    if (a == 0xC2 && v == 3) {
      header_bytes_ = 0;  // (the sync byte found: the header begins)
      header_end_ = 0;
    } else if (a == 0xC0 && v == 0 && ram[0xC2] == 3 && cpu.instruction_pc() == kCfsTaken) {
      fast_forward_after_bd_ = true;  // (&F7EE: the byte is read from &BD next)
    }
  }
  if (a < 0x8000) {
    if (mrb_ram(a)) [[unlikely]] {
      mrb_[a] = v;
    } else {
      ram[a] = v;
    }
    return;
  }
  if (a < 0xC000) {
    write_external_rom(a, v);
    return;
  }
  if (voxbox_ && (a & 0xFFC0) == 0xC000) [[unlikely]] {
    voxbox_->write(static_cast<std::uint8_t>(a & 0x3F), static_cast<int>(frame_cycle_), synth);  // (the address: A0-A5)
  }
  if (a >= 0xFC00 && a < 0xFF00) {
    if (io_write_hook) {
      io_write_hook(a, v);
    }
    if (a < 0xFD00) {
      write_fred(a, v);
    } else if (a >= 0xFE00) {
      ula_write(a & 0x0F, v);
    }
  }
}

std::uint8_t Machine::peek(std::uint16_t a) const {
  if (a < 0x8000) {
    return mrb_ram(a) ? mrb_[a] : ram[a];
  }
  if (a < 0xC000) {
    switch (page_ & 0x0E) {
    case 0x08: return keyboard(a);
    case 0x0A: return basic_[a & 0x3FFF];
    default: return read_external_rom(a);
    }
  }
  if (a >= 0xFC00 && a < 0xFF00) {
    if (a >= 0xFE00) {
      switch (a & 0x0F) {
      case 0x0: return ula().isr;
      case 0x4: return data_shift_;
      default: return 0xFE;
      }
    }
    if (has_plus3() && a >= 0xFCC4 && a < 0xFCC8) {
      return fdc.peek(a & 3);
    }
    if (config_.plus1 && a == 0xFC70) {
      return adc.peek();
    }
    return static_cast<std::uint8_t>(a >> 8);
  }
  return os_[a & 0x3FFF];
}

// ---- loader acceleration ----


// The OS 1.00's tape filing system takes each event of the receiver (High Tone, Receive Full) in its interrupt
// handler, which reads the data register at &F4FF whatever the event, and keeps its state in &C2: 1 waiting for
// the tone, 2 for a block's sync byte, 3 its header (each byte handed to the foreground through &BD and &C0), 4 its
// data (stored by the handler itself), 5 its CRC.
bool Machine::cfs_wants_more() const {
  const int state = ram[0xC2];
  // (not the CRC's, after which some loaders (Robico's) need the gap as it comes; the header's, which the foreground
  // takes one at a time, go on when it has taken one: fast_forward_now_)
  return state == 1 || state == 2 || state == 4;
}

// The tape, run edge by edge at once through the receiver until it has something new for the OS (Receive Full, or
// High Tone raised again), the machine's time standing still, the tape moving on as it would have.
void Machine::fast_forward_tape() {
  if (comms_ != 0 || !motor_ || !deck.playing() || deck.recording()) {
    return;
  }
  // first the tape up to now, as the tick would have taken it (an edge at this very tick included)
  if (const bool level = deck.ear_bit(static_cast<std::int64_t>(cycles_)); level != tape_level_) {
    tape_edge(level, static_cast<std::int64_t>(cycles_ - last_edge_) * 8);
    last_edge_ = cycles_;
  }
  auto elapsed = static_cast<std::int64_t>(cycles_ - last_edge_);
  bool moved = false;
  const std::uint8_t events = kReceiveFull | kHighTone;
  while ((isr_ & events) == 0) {
    const auto remaining = deck.cycles_to_next_edge(static_cast<std::int64_t>(cycles_));
    if (remaining < 0) {
      break;  // the tape ran out
    }
    const bool before = deck.ear_level();
    deck.skip_edge(static_cast<std::int64_t>(cycles_), 0);
    moved = true;
    const auto length = elapsed + remaining;
    elapsed = 0;
    if (before && !deck.ear_level()) {
      tape_receive_pulse(length * 8);
    }
  }
  if (moved) {
    last_edge_ = cycles_;
    tape_level_ = deck.ear_level();
  }
}

// ---- the tape ----

// A high half-cycle ended: its length in 16 MHz clocks (ElectronFpga's receiver). 2400 Hz's halves are about 3,333
// clocks, 1200 Hz's 6,667: 5,000 tells them apart; under 500 is noise. A high tone raises High Tone Detect; a long
// pulse in it is a start bit; eight data bits (a 1 is two short pulses, the second ignored) raise Receive Full
// with the last; then the stop bit, and either the next start bit or the tone again.
void Machine::tape_receive_pulse(std::int64_t length16) {
  if (length16 <= 500) {
    return;
  }
  const bool long_pulse = length16 > 5000;
  if (!cin_data_ && !cin_tone_ && !long_pulse) {
    cin_tone_ = true;
    cin_bits_ = 0;
    isr_ = static_cast<std::uint8_t>(isr_ | kHighTone);
    update_irq();
  } else if (!cin_data_ && cin_tone_ && long_pulse) {
    cin_data_ = true;
    cin_tone_ = false;
    cin_bits_ = 0;
  } else if (cin_data_ && ignore_next_) {
    ignore_next_ = false;
  } else if (cin_data_ && cin_bits_ < 9) {
    if (cin_bits_ < 8) {
      data_shift_ = static_cast<std::uint8_t>((data_shift_ >> 1) | (long_pulse ? 0 : 0x80));
      if (cin_bits_ == 7) {
        isr_ = static_cast<std::uint8_t>(isr_ | kReceiveFull);
        update_irq();
      }
    }
    ignore_next_ = !long_pulse;
    ++cin_bits_;
  } else if (cin_data_ && cin_bits_ == 9) {
    cin_bits_ = 0;
    if (long_pulse) {
      cin_tone_ = false;  // the next byte's start bit
    } else {
      cin_data_ = false;  // the tone again
      cin_tone_ = true;
      isr_ = static_cast<std::uint8_t>(isr_ | kHighTone);
      update_irq();
    }
  }
}

void Machine::tape_edge(bool level, std::int64_t length16) {
  if (tape_level_ && !level && comms_ == 0 && motor_) {
    tape_receive_pulse(length16);
  }
  tape_level_ = level;
}

// The transmitter's bit clock (ElectronFpga's coutbits): after Transmit Empty is cleared (a byte written to
// &FE04), a start bit, the eight data bits (low first) and a stop bit go out, and Transmit Empty is raised with the
// last data bit.
void Machine::transmit_bit_clock() {
  if (tx_bits_ == 0) {
    if ((isr_ & kTransmitEmpty) == 0) {
      tx_bits_ = 9;
    }
    return;
  }
  if (tx_bits_ == 1) {
    isr_ = static_cast<std::uint8_t>(isr_ | kTransmitEmpty);
    update_irq();
  }
  if (comms_ == 2 && tx_bits_ != 9) {
    data_shift_ = static_cast<std::uint8_t>((data_shift_ >> 1) | 0x80);  // shifted out, a 1 (the stop bit) behind
  }
  --tx_bits_;
}

// ---- the cycle ----

void Machine::execute_frame(bool render) {
  frame_cycle_ = 0;
  printed.clear();
  for (;;) {
    const bool vsync_before = vsync_;
    tick(render);
    ++frame_cycle_;
    if (!vsync_before && vsync_ && frame_cycle_ > kNominalFrameTicks / 4) {
      break;
    }
    if (frame_cycle_ >= kNominalFrameTicks * 2) {
      break;
    }
  }
  last_frame_cycles_ = static_cast<int>(frame_cycle_);
  monitor.end_frame();
  ++frame_count;
}

std::span<const std::int16_t> Machine::end_audio_frame() {
  if (voxbox_) {
    voxbox_->end_frame(static_cast<int>(frame_cycle_), synth);
  }
  return synth.end_frame(frame_cycle_);
}

void Machine::tick(bool render) {
  video_tick(render);
  cpu_tick();
  ula_tick();
  if ((h_ & 1) != 0) {
    // the microsecond's devices
    adc.tick();
    if (has_plus3()) {
      fdc.clock(2);  // (INTRQ and DRQ go nowhere: the Plus 3's filing systems poll the status register)
      if (config_.rear == Socket::Pegasus400) {
        cpu.set_nmi(fdc_nmi_ && fdc.drq());  // (the Pegasus 400's DRQ, when its latch sends it)
      } else if (config_.rear == Socket::Cumana) {
        drives_[0].motor_on = drives_[1].motor_on = cumana_motor_;  // (the 1793 has no motor line: the latch's)
        rtc_.tick();
      }
    }
    for (int c = 0; c < 2; ++c) {
      if (config_.carts[static_cast<std::size_t>(c)].kind == CartKind::Click) {
        cart_state_[c == 1 ? 0 : 1].rtc.tick();
      }
    }
    if (voxbox_ && (h_ & 7) == 1) {
      // the chip's load request (ready for an allophone) is the NMI (MAME's voxbox: lrq to nmi_w)
      const bool lrq = voxbox_->at(static_cast<int>(frame_cycle_), synth).load_request();
      if (lrq != voxbox_nmi_) {
        voxbox_nmi_ = lrq;
        cpu.set_nmi(lrq);
      }
    }
    if (sound_expansion() && ++sn_count_ == 4) {
      sn_count_ = 0;
      sn_.tick(false, 0, synth, frame_cycle_);  // (16 MHz / 4 into the chip: 250 kHz)
    }
    if (printer_busy_ > 0) {
      --printer_busy_;
    }
  }
  // the line and the field
  if (++h_ == kLineTicks) {
    h_ = 0;
    const int last = field_ == 0 ? 311 : 312;
    if (v_ == last) {
      v_ = 0;
      field_ ^= 1;
      // the field's first address
      row_addr_ = screen_base_;
      byte_addr_ = screen_base_;
    } else {
      ++v_;
    }
  }
  ++cycles_;
}

bool Machine::contended() const {
  if (mode40_ || h_ >= kActiveTicks || char_row_ >= 8) {
    return false;
  }
  return v_ < (text_ ? kTextLines : kGraphicsLines);
}

void Machine::video_tick(bool render) {
  // the syncs: HSYNC 4 us from pixel 768; VSYNC two and a half lines, from a line's start in field 0 and half a
  // line in in field 1
  hsync_ = h_ >= kHsyncStart && h_ < kHsyncEnd;
  if (field_ == 0) {
    if (v_ == kVsyncStart - 1 && h_ == kLineTicks - kEarly) vsync_ = true;
    if (v_ == kVsyncEnd && h_ == kHalfLine - kEarly) vsync_ = false;
  } else {
    if (v_ == kVsyncStart && h_ == kHalfLine - kEarly) vsync_ = true;
    if (v_ == kVsyncEnd && h_ == kLineTicks - kEarly) vsync_ = false;
  }
  if (!text_) {
    char_row_ &= 7;  // the row counter's top bit is held at zero in a graphics mode
  }
  const bool last_line = char_row_ == (text_ ? 9 : 7);
  // the interrupts: display end with HSYNC on the last line of the picture, the RTC on line 99
  if (h_ == kHsyncStart && v_ == (text_ ? kTextLines : kGraphicsLines) - 1) {
    isr_ = static_cast<std::uint8_t>(isr_ | kDisplayEnd);
    update_irq();
    if (interrupt_hook) {
      interrupt_hook(kDisplayEnd, v_, h_, field_);
    }
  }
  if (field_ == 0 ? v_ == kRtcLine - 1 && h_ == kLineTicks - kEarly : v_ == kRtcLine && h_ == kHalfLine - kEarly) {
    isr_ = static_cast<std::uint8_t>(isr_ | kRtc);
    update_irq();
    if (interrupt_hook) {
      interrupt_hook(kRtc, v_, h_, field_);
    }
  }
  // HSYNC: a row's last line takes the next row's address from where the line's fetches stopped; any other line
  // goes back to its row's start
  if (h_ == kHsyncStart) {
    if (last_line) {
      row_addr_ = static_cast<std::uint16_t>(byte_addr_ & 0x7FC0);
    } else {
      byte_addr_ = row_addr_;
    }
  }
  if (h_ == kHsyncEnd) {
    const int last = field_ == 0 ? 311 : 312;
    char_row_ = v_ == last || last_line ? 0 : char_row_ + 1;
  }

  // the pixels
  const bool active = h_ < kActiveTicks && char_row_ < 8 && v_ < (text_ ? kTextLines : kGraphicsLines);
  if (active) {
    const std::uint8_t d = ram[static_cast<std::size_t>(byte_addr_ | (char_row_ & 7))];
    // each pixel's clocks: a byte is 8 clocks in an 80-column mode, 16 in a 40-column one
    const int ppb = 8 / bpp_;
    const int clocks_per_pixel = (mode40_ ? 16 : 8) / ppb;
    const int first = mode40_ ? (h_ & 1) * 8 : 0;
    for (int c = 0; c < 8;) {
      const int i = (first + c) / clocks_per_pixel;
      int idx;
      switch (bpp_) {
      case 1: idx = ((d >> (7 - i)) & 1) << 3; break;
      case 2: idx = (((d >> (7 - i)) & 1) << 3) | (((d >> (3 - i)) & 1) << 1); break;
      default:
        idx = (((d >> (7 - i)) & 1) << 3) | (((d >> (5 - i)) & 1) << 2) | (((d >> (3 - i)) & 1) << 1) |
              ((d >> (1 - i)) & 1);
        break;
      }
      const std::uint32_t colour = palette_[static_cast<std::size_t>(idx)];
      for (const int end = std::min(8, c + clocks_per_pixel); c < end; ++c) {
        pixels_[static_cast<std::size_t>(c)] = colour;
      }
    }
  } else {
    pixels_.fill(0xFF000000u);
  }
  // the address moves on a byte (8 bytes on: the next character cell) at each byte's end, while the line's fetches
  // run; past &7FFF it wraps into the mode's screen
  if (h_ < kActiveTicks && (!mode40_ || (h_ & 1) != 0)) {
    byte_addr_ = static_cast<std::uint16_t>((byte_addr_ + 8) & 0x7FFF);
    if ((byte_addr_ & 0x7800) == 0) {
      byte_addr_ = static_cast<std::uint16_t>(mode_base_ | (byte_addr_ & 0x07F8));
    }
  }
  monitor.video_dots(pixels_.data(), 8, hsync_, vsync_, render);
}

// The 6502's clock (ElectronFpga's clock generator, its "2 MHz with contention" mode): an access to the ROMs ends in
// its own 2 MHz tick; one to RAM or the I/O pages (the keyboard too) stops the clock until the end of a 1 MHz cycle
// (an odd tick) after the one it began in, and RAM's waits besides while the ULA fetches the screen in modes 0-3.
void Machine::cpu_tick() {
  if (cpu_held_) {
    return;
  }
  if (!cpu_waiting_) {
    const bool starting = cpu.sync();
    // loader acceleration: the interrupt whose handler took a byte has returned (the stack above the handler's frame,
    // interrupts enabled again: the handler has acknowledged High Tone, so a new one is seen, and the next byte's
    // interrupt can't nest inside it)
    if (fast_forward_now_ && starting) [[unlikely]] {
      fast_forward_now_ = false;
      if (ram[0xC2] == 3) {
        fast_forward_tape();
      }
    }
    if (fast_forward_pending_ && starting && (cpu.P & 0x04) == 0 &&
        static_cast<std::uint8_t>(cpu.S - fast_forward_stack_) >= 5 &&
        static_cast<std::uint8_t>(cpu.S - fast_forward_stack_) < 0x80) [[unlikely]] {
      fast_forward_pending_ = false;
      if (cfs_wants_more()) {
        fast_forward_tape();
      }
    }
    cpu.decode();
    if (starting && step_hook) {
      if (cpu.interrupting()) {
        interrupt_pending_ = true;
      } else {
        step_hook(cpu.instruction_pc(), interrupt_pending_);
        interrupt_pending_ = false;
      }
    }
    wait_slot_ = slot_of(cpu.address());
    wait_from_ = cycles_;
    cpu_waiting_ = true;
  }
  bool go = true;
  if (wait_slot_ != Slot::Rom) {
    go = (h_ & 1) != 0 && cycles_ > wait_from_ && (wait_slot_ == Slot::Io || !contended());
  }
  if (go) {
    cpu_waiting_ = false;
    cpu.access();
  }
}

// The ULA's counters: the sound, the cassette's edges and its transmitter.
void Machine::ula_tick() {
  // sound: the output toggles every 16 (S + 1) us (S the divider at &FE06) while the sound mode is selected
  int bit_clocks = 0;  // the transmitter's bit clock (it runs off the same counter)
  if (comms_ == 1) {
    if (sound_count_ <= 0) {
      sound_count_ = 32 * (counter_ + 1);
      sound_bit_ = !sound_bit_;
      bit_clocks = 1;
    }
    --sound_count_;
  }
  const int level = sound_bit_ ? 40 * volume_ : 0;
  if (level != sound_level_) {
    synth.add_delta(frame_cycle_, level - sound_level_, level - sound_level_);
    sound_level_ = level;
  }
  // the tape's edges
  if (deck.recording()) {
    // cassette output: a bit every 1,664 ticks: a 0 one cycle of 1202 Hz, a 1 two of 2404 Hz
    if (comms_ == 2 && motor_) {
      const int q = tx_count_ / kTxQuarterTicks;
      const bool zero = tx_bits_ == 9 || (tx_bits_ > 0 && (data_shift_ & 1) == 0);
      const bool out = zero ? q < 2 : (q & 1) == 0;
      if (out != tx_level_) {
        tx_level_ = out;
        deck.record_level(out, static_cast<std::int64_t>(cycles_));
      }
    }
  } else if (deck.playing()) {
    const bool level_now = deck.ear_bit(static_cast<std::int64_t>(cycles_));
    if (level_now != tape_level_) {
      tape_edge(level_now, static_cast<std::int64_t>(cycles_ - last_edge_) * 8);
      last_edge_ = cycles_;
    }
  }
  // the transmitter's bit clock: every 832 us in the output mode; with each sound toggle in the sound mode; and every
  // 16 MHz clock the cassette input is low in the input mode (the counter held at zero)
  if (comms_ == 2) {
    if (++tx_count_ >= kTxBitTicks) {
      tx_count_ = 0;
      bit_clocks = 1;
    }
  } else if (comms_ == 0 && !tape_level_) {
    bit_clocks = 10;
  }
  for (int i = 0; i < bit_clocks; ++i) {
    transmit_bit_clock();
  }
}

// ---- the Plus 3 ----

// The drive control latch at &FCC0: bit 0 drive 0, bit 1 drive 1, bit 2 the side, bit 3 single density, bit 5
// low resets the 1770 (as the BBC's Acorn 1770 interface).
void Machine::disc_control_write(std::uint8_t value) {
  disc_control_ = value;
  if (!has_plus3()) {
    return;
  }
  if (config_.rear == Socket::Cumana) {
    // bit 0 the side, bits 1 and 2 the drives, 3 single density, 4 the motors, 5 head load (MAME's cumana.cpp)
    const int d = (value & 2) != 0 ? 0 : (value & 4) != 0 ? 1 : -1;
    cumana_motor_ = (value & 0x10) != 0;
    fdc.select(d, value & 1, (value & 0x08) == 0);
    return;
  }
  const int drive = (value & 1) != 0 ? 0 : (value & 2) != 0 ? 1 : -1;
  if (config_.rear == Socket::Pegasus400) {
    fdc_nmi_ = (value & 0x10) != 0;  // (its bit 5 is head load, not the chip's reset)
  } else if ((value & 0x20) == 0) {
    fdc.reset();
  }
  fdc.select(drive, (value >> 2) & 1, (value & 0x08) == 0);
}

void Machine::insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk) {
  drives_[static_cast<std::size_t>(drive & 1)].disk = std::move(disk);
}

// ---- state ----

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("electron_machine", 1, [&] {
    cpu.sync_state(ar);
    ar.section("ula", 1, [&] {
      ar.sync("isr", isr_);
      ar.sync("ier", ier_);
      ar.sync("power_on_reset", power_on_reset_);
      ar.sync("clear_por", clear_por_);
      ar.sync("screen_base", screen_base_);
      ar.sync("page", page_);
      ar.sync("counter", counter_);
      ar.sync("control", control_);
      ar.sync("comms", comms_);
      ar.sync_array("palette", std::span(palette_regs_));
      ar.sync("mode", mode_);
      ar.sync("motor", motor_);
      ar.sync("caps", caps_);
      ar.sync("ext_rom", ext_rom_);
      ar.sync("h", h_);
      ar.sync("v", v_);
      ar.sync("field", field_);
      ar.sync("char_row", char_row_);
      ar.sync("row_addr", row_addr_);
      ar.sync("byte_addr", byte_addr_);
      ar.sync("hsync", hsync_);
      ar.sync("vsync", vsync_);
      ar.sync("cpu_held", cpu_held_);
      ar.sync("cpu_waiting", cpu_waiting_);
      auto slot = static_cast<std::uint8_t>(wait_slot_);
      ar.sync("wait_slot", slot);
      wait_slot_ = static_cast<Slot>(slot);
      ar.sync("wait_from", wait_from_);
      ar.sync_array("keys", std::span(key_columns_));
      ar.sync("last_edge", last_edge_);
      ar.sync("tape_level", tape_level_);
      ar.sync("cin_data", cin_data_);
      ar.sync("cin_tone", cin_tone_);
      ar.sync("ignore_next", ignore_next_);
      ar.sync("cin_bits", cin_bits_);
      ar.sync("data_shift", data_shift_);
      ar.sync("fast_forward_pending", fast_forward_pending_);
      ar.sync("fast_forward_now", fast_forward_now_);
      ar.sync("fast_forward_after_bd", fast_forward_after_bd_);
      ar.sync("header_bytes", header_bytes_);
      ar.sync("header_end", header_end_);
      ar.sync("fast_forward_stack", fast_forward_stack_);
      ar.sync("tx_count", tx_count_);
      ar.sync("tx_bits", tx_bits_);
      ar.sync("tx_half", tx_half_);
      ar.sync("tx_level", tx_level_);
      ar.sync("sound_count", sound_count_);
      ar.sync("sound_bit", sound_bit_);
      ar.sync("sound_level", sound_level_);
    });
    deck.sync_state(ar);
    adc.sync_state(ar);
    if (has_plus3()) {
      fdc.sync_state(ar);
      drives_[0].sync_state(ar);
      drives_[1].sync_state(ar);
      ar.sync("disc_control", disc_control_);
    }
    if (config_.plus1) {
      ar.section("plus1", 1, [&] {
        ar.sync("printer_data", printer_data_);
        ar.sync("printer_busy", printer_busy_);
      });
    }
    if (voxbox_) {
      ar.section("voxbox", 1, [&] {
        voxbox_->sync_fields(ar);
        ar.sync("nmi", voxbox_nmi_);
      });
    }
    if (config_.sideways) {
      ar.section("sideways", 1, [&] {
        for (std::size_t i = 0; i < 4; ++i) {
          if (sideways_ram_[i]) {
            ar.sync_vector(i == 0 ? "ram4" : i == 1 ? "ram5" : i == 2 ? "ram6" : "ram7", sideways_[i]);
          }
        }
      });
    }
    for (std::size_t c = 0; c < 2; ++c) {
      if (config_.carts[c].kind == CartKind::Rom) {
        continue;
      }
      auto& st = cart_state_[c == 1 ? 0 : 1];
      ar.section(c == 1 ? "banked_cart_rear" : "banked_cart_front", 1, [&] {
        if (config_.carts[c].kind == CartKind::MegaGames) {
          ar.sync_vector("flash", config_.carts[c].rom);  // (written to as RAM)
        }
        ar.sync_vector("ram", st.ram);
        ar.sync("page", st.page);
        ar.sync("control", st.control);
        ar.sync("rom_select", st.rom_select);
        ar.sync("rom_latch", st.rom_latch);
        if (config_.carts[c].kind == CartKind::Click) {
          st.rtc.sync_state(ar);
        }
      });
    }
    if (config_.rear != Socket::Cartridge) {
      ar.section("rear_socket", 1, [&] {
        ar.sync_vector("ram", rear_ram_);
        ar.sync_array("abr_locked", std::span(abr_locked_));
        ar.sync("aqr_page", aqr_page_);
        ar.sync("fdc_nmi", fdc_nmi_);
        ar.sync("sn_latch", sn_latch_);
        ar.sync("sn_enable", sn_enable_);
        ar.sync("sn_count", sn_count_);
        if (sound_expansion()) {
          sn_.sync_state(ar);
        }
        if (config_.rear == Socket::Cumana) {
          rtc_.sync_state(ar);
          ar.sync("cumana_motor", cumana_motor_);
        }
      });
    }
    monitor.sync_state(ar);
    synth.sync_state(ar);
    ar.sync_vector("ram", ram);
    if (config_.mrb != Mrb::None) {
      ar.section("mrb", 1, [&] {
        ar.sync_vector("ram", mrb_);
        ar.sync("mapped", mrb_mapped_);
        ar.sync("vdu_drivers", vdu_drivers_);
      });
    }
    if (config_.plus3 == Plus3::AdfsDfs) {
      ar.sync_vector("dfs_ram", dfs_);
    }
    ar.sync("cycles", cycles_);
    ar.sync("frame_count", frame_count);
    if (ar.is_reading()) {
      set_mode(control_);
      update_palette();
      update_irq();
    }
  });
}

} // namespace vitrine::cores::electron
