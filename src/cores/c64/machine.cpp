// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/c64/machine.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::c64 {

namespace {

// The clocks: PAL 17.734475 MHz / 18, NTSC 14.31818 MHz / 14.
constexpr std::uint32_t kPalHz = 985'248;
constexpr std::uint32_t kNtscHz = 1'022'727;
constexpr std::uint32_t kPalNHz = 1'023'440;  // the Drean's (VICE's)

std::uint32_t clock_of(Model model) {
  return model == Model::C64PalN ? kPalNHz : is_pal(model) ? kPalHz : kNtscHz;
}

} // namespace

devices::Vic2Revision vic_revision(Model model) {
  using R = devices::Vic2Revision;
  switch (model) {
    case Model::Max:  // (the 6566: the first 6567's timing, 64 cycles by 262 lines, with a static RAM's bus)
    case Model::C64NtscEarly: return R::Ntsc6567R56A;
    case Model::C64Pal:
    case Model::C64Sx: return R::Pal6569R3;
    case Model::C64PalEarly: return R::Pal6569R1;
    case Model::C64cPal:
    case Model::C64Gs: return R::Pal8565;
    case Model::C64cNtsc: return R::Ntsc8562;
    case Model::C64PalN: return R::PalN6572;
    default: return R::Ntsc6567R8;
  }
}

bool is_pal(Model model) {
  return model == Model::C64Pal || model == Model::C64PalEarly || model == Model::C64cPal || model == Model::C64Gs ||
         model == Model::C64PalN || model == Model::C64Sx;
}

bool is_c64c(Model model) { return model == Model::C64cPal || model == Model::C64cNtsc || model == Model::C64Gs; }

std::uint8_t Link::read(std::uint16_t address) { return m->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { m->write(address, value); }

Machine::Machine(Config config)
    : deck(*this, static_cast<double>(clock_of(config.model)) / 3'500'000.0),
      config_(std::move(config)), cpu_(link_, devices::M6502Variant::Nmos6502), vic_(vic_revision(config_.model)),
      ram_(0x10000, 0) {
  config_.kernal.resize(0x2000, 0xFF);
  config_.basic.resize(0x2000, 0xFF);
  config_.chargen.resize(0x1000, 0xFF);
  const auto cia_model = is_c64c(config_.model) ? devices::Cia6526::Model::Mos8521 : devices::Cia6526::Model::Mos6526;
  cia1_.set_model(cia_model);
  cia2_.set_model(cia_model);
  vic_.set_bus({ram_.data(), config_.chargen.data(), color_ram_.data(), nullptr, &cpu_data_});
  cpu_.set_ane_magic(0xEF);  // the 6510's (VICE x64sc; its CPU/ane tests)
  cpu_.set_stall_credit(true);  // VICE's: a DMA steal adds at most a cycle to an interrupt's delay
  config_.sid.clock_hz = cpu_hz();
  sid_ = std::make_unique<devices::Sid>(config_.sid);
  for (std::size_t i = 0; i < 2; ++i) {
    if (config_.extra_sid_base[i] != 0) {
      auto c = config_.sid;
      c.chip = config_.extra_sid_chip[i];
      extra_sids_[i] = std::make_unique<devices::Sid>(c);
    }
  }
  if (!config_.drive1581_rom.empty()) {
    drive1581_ = std::make_unique<devices::Cbm1581>(devices::Cbm1581::Config{config_.drive1581_rom, 8});
  } else if (!config_.drive1571_rom.empty()) {
    drive1571_ = std::make_unique<devices::Cbm1571>(devices::Cbm1571::Config{config_.drive1571_rom, 8});
  } else if (!config_.drive_rom.empty()) {
    drive_ = std::make_unique<devices::Cbm1541>(devices::Cbm1541::Config{config_.drive_rom, 8});
  }
  if (config_.printer) {
    printer_ = std::make_unique<devices::CbmSerialPrinter>(4);
  }
  if (config_.reu_kb > 0) {
    reu_ = std::make_unique<Reu>(config_.reu_kb);
  }
  if (config_.georam_kb > 0) {
    georam_ = std::make_unique<GeoRam>(config_.georam_kb);
  }
  // room for the longest frame's samples (a frame that rolls on: two of them), and some
  sid_audio_.assign(static_cast<std::size_t>(sid_->max_samples(2 * 65 * 312)) + 64, 0);
  for (std::size_t i = 0; i < 2; ++i) {
    if (extra_sids_[i]) {
      extra_audio_[i].assign(sid_audio_.size(), 0);
    }
  }
  power_on();
}

std::uint32_t Machine::cpu_hz() const { return clock_of(config_.model); }

void Machine::power_on() {
  // DRAM comes up in runs of $00 and $FF (VICE's default pattern: 64 bytes each way)
  for (std::size_t a = 0; a < ram_.size(); ++a) {
    ram_[a] = (a & 0x40) != 0 ? 0xFF : 0x00;
  }
  if (is_max()) {
    // nothing past its 2K, unless the cartridge has RAM: the VIC-II reads an empty bus
    const std::size_t end = cart_ && cart_->has_max_ram() ? std::size_t{2} * kMaxRamEnd : kMaxRamEnd;
    std::fill(ram_.begin() + static_cast<std::ptrdiff_t>(end), ram_.end(), std::uint8_t{0xFF});
  }
  // the colour RAM's nibbles are random on the chip; a fixed pattern keeps runs deterministic
  for (std::size_t a = 0; a < color_ram_.size(); ++a) {
    color_ram_[a] = static_cast<std::uint8_t>((a * 7 + 3) & 0x0F);
  }
  port_.power_on();
  vic_.power_on();
  if (cart_) {
    cart_->power_on();
    cartridge_changed();
  } else {
    vic_.set_ultimax(is_max());
    vic_.set_bus({ram_.data(), config_.chargen.data(), color_ram_.data(), nullptr, &cpu_data_});
  }
  cia1_.reset();
  cia2_.reset();
  cpu_.power_on();
  sid_->reset();
  for (auto& s : extra_sids_) {
    if (s) {
      s->reset();
    }
  }
  extra_regs_ = {};
  pot_latch_ = pot_pending_ = {0xFF, 0xFF};
  pot_time_ = cycles_;
  if (drive1581_) {
    drive1581_->power_on();
  }
  if (drive1571_) {
    drive1571_->power_on();
  }
  if (reu_) {
    reu_->power_on();
  }
  if (georam_) {
    georam_->power_on();
  }
  if (drive_) {
    drive_->power_on();
  }
  if (printer_) {
    printer_->power_on();
  }
  drive_acc_ = 0;
  iec_port_ = 0x3F;
  cpu_data_ = 0;
  update_banking();
  update_vic_bank(false);
  tod_acc_ = 0;
  update_tape();
}

void Machine::reset() {
  clock_sid(cycles_);
  if (cart_) {
    cart_->reset();  // the cartridge sees the RESET line too
    cartridge_changed();
  }
  sid_->reset();  // the RESET line reaches the SID's RES pin
  for (auto& s : extra_sids_) {
    if (s) {
      s->reset();
    }
  }
  if (drive1581_) {
    drive1581_->reset();
  }
  if (drive1571_) {
    drive1571_->reset();
  }
  if (reu_) {
    reu_->reset();  // the RESET line reaches the REC
  }
  if (georam_) {
    georam_->reset();
  }
  if (drive_) {
    drive_->reset();  // and the serial bus's RESET, the drive's
  }
  port_.power_on();
  cia1_.reset();
  cia2_.reset();
  cpu_.reset_now();
  update_banking();
  update_vic_bank(false);
}

// ---- the PLA ----

// Without a cartridge (GAME and EXROM high), LORAM, HIRAM and CHAREN from the 6510's port choose:
//   $A000-$BFFF  BASIC when LORAM and HIRAM
//   $D000-$DFFF  I/O when CHAREN and (LORAM or HIRAM); the character ROM when not CHAREN and (LORAM or
//                HIRAM); RAM otherwise
//   $E000-$FFFF  the KERNAL when HIRAM
// A cartridge's EXROM (8K) puts ROML at $8000 when LORAM and HIRAM; with GAME too (16K), ROMH replaces BASIC at
// $A000 whenever HIRAM. GAME alone is Ultimax: RAM only at $0000-$0FFF, ROML at $8000, I/O at $D000, ROMH at $E000
// and nothing else (the PLA's table, the C64's 32 memory configurations). The MAX Machine is wired so for good.
void Machine::update_banking() {
  if (is_max()) {
    map_.fill(Source::Open);
    map_[0x0] = Source::MaxRam;
    map_[0xD] = Source::Io;
    if (cart_) {
      map_[0x8] = map_[0x9] = Source::RomL;
      map_[0xE] = map_[0xF] = Source::RomH;
    }
    return;
  }
  const std::uint8_t pins = port_.outputs();
  const bool loram = (pins & 1) != 0, hiram = (pins & 2) != 0, charen = (pins & 4) != 0;
  const bool exrom = cart_ && cart_->exrom(), game = cart_ && cart_->game();
  map_.fill(Source::Ram);
  if (game && !exrom) {
    std::fill(map_.begin() + 1, map_.end(), Source::Open);
    map_[0x8] = map_[0x9] = Source::RomL;
    map_[0xD] = Source::Io;
    map_[0xE] = map_[0xF] = Source::RomH;
    return;
  }
  if (loram && hiram) {
    map_[0xA] = map_[0xB] = Source::Basic;
  }
  if (loram || hiram) {
    map_[0xD] = charen ? Source::Io : Source::CharRom;
  }
  if (hiram) {
    map_[0xE] = map_[0xF] = Source::Kernal;
  }
  if (exrom) {
    if (loram && hiram) {
      map_[0x8] = map_[0x9] = Source::RomL;
    }
    if (game && hiram) {
      map_[0xA] = map_[0xB] = Source::RomH;
    }
  }
}

// ---- the expansion port ----

void Machine::insert_cartridge(Cartridge cart) {
  cart_ = std::move(cart);
  power_on();
}

void Machine::eject_cartridge() {
  cart_.reset();
  power_on();
}

// The cartridge's lines or banks moved: the map, and what the VIC-II sees (Ultimax: ROMH in its $3000s).
void Machine::cartridge_changed() {
  cart_->changed = false;
  update_banking();
  vic_.set_ultimax(is_max() || cart_->vic_ultimax());
  vic_.set_bus({ram_.data(), config_.chargen.data(), color_ram_.data(), cart_->romh(), &cpu_data_});
}

std::uint8_t Machine::peek(std::uint16_t a) const {
  if (a < 2) {
    return port_.read(a, cycles_);
  }
  switch (map_[a >> 12]) {
    case Source::Basic: return config_.basic[a & 0x1FFF];
    case Source::Kernal: return config_.kernal[a & 0x1FFF];
    case Source::CharRom: return config_.chargen[a & 0x0FFF];
    case Source::Io: return io_peek(a);
    case Source::RomL: return cart_->roml() != nullptr ? cart_->roml()[a & 0x1FFF] : vic_.phi1_data();
    case Source::RomH: return cart_->romh() != nullptr ? cart_->romh()[a & 0x1FFF] : vic_.phi1_data();
    case Source::Open: return vic_.phi1_data();
    case Source::MaxRam: return max_ram_at(a) ? ram_[a] : vic_.phi1_data();
    default: return ram_[a];
  }
}

std::uint8_t Machine::read(std::uint16_t a) {
  // A CPU held by RDY while the VIC has the bus: no access happens (and nothing read has effects)
  if (vic_.owns_phi2()) {
    return cpu_data_;
  }
  // A read in a cycle where BA is low is held: the CPU repeats it until BA is high, and only that last read counts.
  // The ones before it read without effect, or a held LDA $DC0D clears the CIA's interrupt flags before the read that
  // counts (Bubble Bobble's loader lost tape edges in a badline that way).
  if (vic_.ba_low() || dma_cycle_) {
    return peek(a);  // (a read held by RDY is made again; one the REU took the bus from is not made at all)
  }
  return bus_read(a);
}

std::uint8_t Machine::dma_read(std::uint16_t a, bool ba_low) {
  if (a < 2 || (ba_low && map_[a >> 12] == Source::Io)) {
    return ram_[a];  // (the 6510's port is inside the CPU: DMA reaches the RAM beneath)
  }
  return bus_read(a);
}

void Machine::dma_write(std::uint16_t a, std::uint8_t v) {
  if (a < 2) {
    ram_[a] = v;
    return;
  }
  write(a, v);
}

std::uint8_t Machine::bus_read(std::uint16_t a) {
  std::uint8_t v = 0;
  if (a < 2) {
    v = port_.read(a, cycles_);
  } else {
    switch (map_[a >> 12]) {
      case Source::Basic: v = config_.basic[a & 0x1FFF]; break;
      case Source::Kernal: v = config_.kernal[a & 0x1FFF]; break;
      case Source::CharRom: v = config_.chargen[a & 0x0FFF]; break;
      case Source::Io: v = io_read(a); break;
      case Source::RomL:
        cart_->roml_read();
        if (cart_->flash_status_reads()) [[unlikely]] {
          v = cart_->flash_read(false, a);  // (the EasyFlash's flash busy, or giving its IDs)
          break;
        }
        v = cart_->roml() != nullptr ? cart_->roml()[a & 0x1FFF] : vic_.phi1_data();
        break;
      case Source::RomH:
        if (cart_->flash_status_reads()) [[unlikely]] {
          v = cart_->flash_read(true, a);
          break;
        }
        v = cart_->romh() != nullptr ? cart_->romh()[a & 0x1FFF] : vic_.phi1_data();
        break;
      case Source::Open: v = vic_.phi1_data(); break;
      case Source::MaxRam: v = max_ram_at(a) ? ram_[a] : vic_.phi1_data(); break;
      default:
        v = ram_[a];
        if (ram_access_hook) {
          ram_access_hook(a, false);
        }
        break;
    }
  }
  cpu_data_ = v;
  return v;
}

void Machine::write(std::uint16_t a, std::uint8_t v) {
  cpu_data_ = v;
  if (a < 2) {
    port_.write(a, v, cycles_);
    update_banking();
    update_tape();
    // the RAM under the port is written too, with what the VIC last fetched (VICE's finding)
    ram_[a] = vic_.phi1_data();
    return;
  }
  if (a == 0xFF00 && reu_) {
    reu_->ff00_written();  // the REU's armed transfer starts (the write itself goes on to the memory)
  }
  const auto source = map_[a >> 12];
  if (source == Source::Io) {
    io_write(a, v);
    return;
  }
  if (is_max()) {
    if (source == Source::MaxRam && max_ram_at(a)) {
      ram_[a] = v;
    } else if (source == Source::MaxRam && cart_) {
      cart_->max_write(v);
    }
    return;
  }
  if (source == Source::RomL) {
    cart_->roml_write(a, v);  // (a cartridge's RAM at ROML, as the Action Replay's)
  }
  if (source == Source::RomH && cart_ && cart_->romh_write(a, v)) {
    return;  // its RAM there instead of the C64's (the Atomic Power's)
  }
  if (source == Source::Open || (source == Source::RomH && cart_ && cart_->game() && !cart_->exrom()) ||
      (source == Source::RomL && cart_ && cart_->game() && !cart_->exrom())) {
    return;  // Ultimax: no RAM there to write
  }
  ram_[a] = v;  // ROMs are written through to the RAM beneath
  if (ram_access_hook) {
    ram_access_hook(a, true);
  }
}

// ---- I/O ----

std::uint8_t Machine::io_peek(std::uint16_t a) const {
  if (is_max() && a >= kMaxIoEnd) {
    return vic_.phi1_data();
  }
  switch ((a >> 8) & 0x0F) {
    case 0x0: case 0x1: case 0x2: case 0x3:
      return vic_.peek(a & 0x3F);
    case 0x4: case 0x5: case 0x6: case 0x7:
      if (const int x = extra_sid_at(a); x >= 0) {
        return extra_sids_[static_cast<std::size_t>(x)]->peek(a & 0x1F);
      }
      return sid_->peek(a & 0x1F);
    case 0x8: case 0x9: case 0xA: case 0xB:
      return static_cast<std::uint8_t>((color_ram_[a & 0x3FF] & 0x0F) | (vic_.phi1_data() & 0xF0));
    case 0xC:
      return cia1_.peek(a & 0x0F);
    case 0xD:
      return cia2_.peek(a & 0x0F);
    case 0xE:
      if (const int x = extra_sid_at(a); x >= 0) {
        return extra_sids_[static_cast<std::size_t>(x)]->peek(a & 0x1F);
      }
      if (georam_) {
        return georam_->read(a & 0xFF);
      }
      return cart_ ? cart_->peek_io1(a, vic_.phi1_data()) : vic_.phi1_data();
    case 0xF:
      if (const int x = extra_sid_at(a); x >= 0) {
        return extra_sids_[static_cast<std::size_t>(x)]->peek(a & 0x1F);
      }
      if (reu_) {
        return reu_->peek(a & 0x1F);
      }
      return cart_ ? cart_->peek_io2(a, vic_.phi1_data()) : vic_.phi1_data();
    default:
      return vic_.phi1_data();
  }
}

std::uint8_t Machine::io_read(std::uint16_t a) {
  if (is_max() && a >= kMaxIoEnd) {
    return vic_.phi1_data();
  }
  switch ((a >> 8) & 0x0F) {
    case 0x0: case 0x1: case 0x2: case 0x3:
      return vic_.read(a & 0x3F);
    case 0xC: {
      const int reg = a & 0x0F;
      if (reg <= 1) {
        update_cia1_inputs();
        input_read = true;
      }
      return cia1_.read(reg);
    }
    case 0xD:
      return cia2_.read(a & 0x0F);
    case 0x4: case 0x5: case 0x6: case 0x7:
      clock_sid(cycles_ - 1);
      if ((a & 0x1F) == 0x19 || (a & 0x1F) == 0x1A) {
        // POTX and POTY: the last round's count (see pot_advance)
        pot_advance(cycles_);
        sid_->set_paddles(pot_latch_[0], pot_latch_[1]);
        input_read = true;
      }
      if (const int x = extra_sid_at(a); x >= 0) {
        return extra_sids_[static_cast<std::size_t>(x)]->read(a & 0x1F);
      }
      return sid_->read(a & 0x1F);
    case 0xE:
    case 0xF:
      if (const int x = extra_sid_at(a); x >= 0) {
        clock_sid(cycles_ - 1);
        return extra_sids_[static_cast<std::size_t>(x)]->read(a & 0x1F);
      }
      if (reu_ && (a & 0x0100) != 0) {
        return reu_->read(a & 0x1F);  // the REC at $DF00, repeated every 32 bytes
      }
      if (georam_ && (a & 0x0100) == 0) {
        return georam_->read(a & 0xFF);  // the GeoRAM's window
      }
      if (cart_) {
        const auto v = (a & 0x0100) != 0 ? cart_->read_io2(a, vic_.phi1_data()) : cart_->read_io1(a, vic_.phi1_data());
        if (cart_->changed) {
          cartridge_changed();
        }
        return v;
      }
      return io_peek(a);
    default:
      return io_peek(a);
  }
}

void Machine::io_write(std::uint16_t a, std::uint8_t v) {
  if (io_write_hook) {
    io_write_hook(a, v);
  }
  if (is_max() && a >= kMaxIoEnd) {
    return;
  }
  switch ((a >> 8) & 0x0F) {
    case 0x0: case 0x1: case 0x2: case 0x3:
      vic_.write(a & 0x3F, v);
      return;
    case 0x8: case 0x9: case 0xA: case 0xB:
      color_ram_[a & 0x3FF] = v & 0x0F;
      return;
    case 0xC:
      if ((a & 0x0F) == 0 || (a & 0x0F) == 2) {
        pot_advance(cycles_);  // (the POT select lines change from here)
      }
      cia1_.write(a & 0x0F, v);
      if ((a & 0x0F) <= 3) {
        update_cia1_inputs();  // (the ports' lines, and with them the light pen's)
      }
      return;
    case 0xD: {
      const int reg = a & 0x0F;
      cia2_.write(reg, v);
      if (reg == 0 || reg == 2) {
        update_vic_bank(reg == 2);
      }
      return;
    }
    case 0x4: case 0x5: case 0x6: case 0x7:
      if (config_.debug_register && a == 0xD7FF) {
        debug_ = {1, v};
        return;
      }
      clock_sid(cycles_ - 1);
      if (const int x = extra_sid_at(a); x >= 0) {
        extra_sids_[static_cast<std::size_t>(x)]->write(a & 0x1F, v);
        extra_regs_[static_cast<std::size_t>(x)][a & 0x1F] = v;
        return;
      }
      sid_->write(a & 0x1F, v);
      sid_regs_[a & 0x1F] = v;
      return;
    case 0xE:
    case 0xF:
      if (const int x = extra_sid_at(a); x >= 0) {
        clock_sid(cycles_ - 1);
        extra_sids_[static_cast<std::size_t>(x)]->write(a & 0x1F, v);
        extra_regs_[static_cast<std::size_t>(x)][a & 0x1F] = v;
        return;
      }
      if (georam_) {
        if ((a & 0x0100) == 0) {
          georam_->write(a & 0xFF, v);
          return;
        }
        if ((a & 0x0080) != 0) {
          georam_->write_register(a, v);  // $DFFE/$DFFF, repeated from $DF80 (an REU there sees the write too)
        }
      }
      if (reu_ && (a & 0x0100) != 0) {
        reu_->write(a & 0x1F, v);
        return;
      }
      if (cart_) {
        if ((a & 0x0100) != 0) {
          cart_->write_io2(a, v);
        } else {
          cart_->write_io1(a, v);
        }
        if (cart_->changed) {
          cartridge_changed();
        }
      }
      return;
    default:
      return;
  }
}

// CIA2's PA0 and PA1 are VA14 and VA15, inverted.
void Machine::update_vic_bank(bool ddr) { vic_.set_bank((~cia2_.port_a()) & 3, ddr); }

void Machine::set_key(int column, int row, bool down) {
  if (column < 0 || column > 7 || row < 0 || row > 7) {
    return;
  }
  auto& m = matrix_[static_cast<std::size_t>(column)];
  m = down ? static_cast<std::uint8_t>(m | (1 << row)) : static_cast<std::uint8_t>(m & ~(1 << row));
}

// The keyboard matrix between CIA1's ports: a key joins its column (port A) and row (port B), so a line
// one side drives low pulls the other low. The joysticks pull port A (2) and B (1) directly.
void Machine::update_cia1_inputs() {
  std::array<std::uint8_t, 8> m = matrix_;
  if (shift_lock_) {
    m[1] |= 0x80;  // SHIFT LOCK holds the left SHIFT down
  }
  const std::uint8_t pa_driven = cia1_.port_a_driven();
  const std::uint8_t pb_driven = cia1_.port_b_driven();
  std::uint8_t pb_in = 0xFF;
  std::uint8_t pa_in = 0xFF;
  for (int col = 0; col < 8; ++col) {
    const std::uint8_t rows = m[static_cast<std::size_t>(col)];
    if ((pa_driven & (1 << col)) == 0) {
      pb_in &= static_cast<std::uint8_t>(~rows);
    }
    if ((rows & ~pb_driven) != 0) {
      pa_in &= static_cast<std::uint8_t>(~(1 << col));
    }
  }
  pa_in &= static_cast<std::uint8_t>(~(joystick_[1] & 0x1F));
  pb_in &= static_cast<std::uint8_t>(~(joystick_[0] & 0x1F));
  cia1_.set_port_a_input(pa_in);
  cia1_.set_port_b_input(pb_in);
  // the VIC-II's LP pin is PB4's line: low while the CIA drives it low, or a key or joystick 1's fire pulls it
  vic_.set_lp((pb_driven & pb_in & 0x10) != 0);
}

// ---- the datasette ----

void Machine::tape_press_play() {
  if (!deck.loaded()) {
    return;
  }
  play_down_ = true;
  update_tape();
}

void Machine::tape_press_record() {
  play_down_ = true;
  deck.record();
  update_tape();
}

void Machine::tape_press_stop() {
  play_down_ = false;
  deck.stop();  // (a recording ends here)
  update_tape();
}

void Machine::update_tape() {
  port_.set_input_low(0x10, play_down_);
  // the motor line: the motor follows it after its run-up or run-down; turned back before then, it never changed
  const bool line = (port_.outputs() & 0x20) == 0;
  if (line != motor_line_) {
    motor_line_ = line;
    motor_due_ = line == motor_on_ ? ~0ULL : cycles_ + kMotorDelay;
  }
  // the write line (port bit 3), while recording
  // (as the tape takes it: a TAP pulse runs from one falling edge of the signal to the next, and the KERNAL starts
  // each pulse by setting bit 3, so the tape's level is the bit inverted; timed the other way, each pulse took half
  // of its neighbour's and no recording loaded)
  deck.record_level((port_.outputs() & 0x08) == 0, static_cast<std::int64_t>(cycles_));
  move_tape();
}

void Machine::move_tape() {
  if (deck.recording()) {
    return;  // (recording, the deck doesn't play)
  }
  const bool moving = play_down_ && motor_on_;
  if (moving && !deck.playing()) {
    deck.play();
    next_tape_edge_ = cycles_;
  } else if (!moving && deck.playing()) {
    (void)deck.ear_bit(static_cast<std::int64_t>(cycles_));
    deck.stop(false);  // the motor stops the tape where it is
  }
  if (!deck.playing() && play_down_ && !deck.loaded() && !deck.recording()) {
    play_down_ = false;
  }
}

// The read line brought up to now: a falling edge sets FLAG; then when it next changes.
void Machine::tape_edge() {
  const auto now = static_cast<std::int64_t>(cycles_);
  const bool level = deck.ear_bit(now);
  if (tape_level_ && !level) {
    cia1_.flag_falling_edge();
  }
  tape_level_ = level;
  const auto wait = deck.cycles_to_next_edge(now);
  next_tape_edge_ = wait < 0 ? ~0ULL : cycles_ + static_cast<std::uint64_t>(std::max<std::int64_t>(wait, 1));
  if (!deck.playing()) {
    // the end of the tape (the deck rewinds): the datasette's keys come up there
    next_tape_edge_ = ~0ULL;
    play_down_ = false;
    port_.set_input_low(0x10, false);
  }
}

// ---- the serial bus ----

// The machine's pulls on the bus to the drive, the drive's cycles due, then the lines back into CIA2.
//
// The drive sees CIA2's port as it stood the cycle before: a write reaches the bus a cycle late. Fast loaders that
// time their reads from a handshake depend on it: without it, Where in the USA is Carmen Sandiego's 2-bit loader
// took the drive's second bit pair for its first (VICE loads it, and so does this).
void Machine::serial_bus() {
  const std::uint8_t pa = iec_port_;
  iec_port_ = cia2_.port_a_driven();
  const bool atn = (pa & 0x08) != 0, clk = (pa & 0x10) != 0, c64_data = (pa & 0x20) != 0;
  // the printer's pull as it stood (it answers the drive's lines after the drive has run)
  const bool data = c64_data || (printer_ && printer_->pulls_data());
  bool drive_clk = false, drive_data = false;
  if (drive_) {
    drive_->set_bus({atn, clk, data});
    drive_acc_ += 1'000'000;
    const std::uint32_t hz = cpu_hz();
    while (drive_acc_ >= hz) {
      drive_acc_ -= hz;
      drive_->tick();
    }
    drive_clk = drive_->pulls_clk();
    drive_data = drive_->pulls_data();
  } else if (drive1571_) {
    drive1571_->set_bus({atn, clk, data});
    drive_acc_ += devices::Cbm1571::kClockHz;
    const std::uint32_t hz = cpu_hz();
    while (drive_acc_ >= hz) {
      drive_acc_ -= hz;
      drive1571_->tick();
    }
    drive_clk = drive1571_->pulls_clk();
    drive_data = drive1571_->pulls_data();
  } else if (drive1581_) {
    drive1581_->set_bus({atn, clk, data});
    drive_acc_ += devices::Cbm1581::kClockHz;
    const std::uint32_t hz = cpu_hz();
    while (drive_acc_ >= hz) {
      drive_acc_ -= hz;
      drive1581_->tick();
    }
    drive_clk = drive1581_->pulls_clk();
    drive_data = drive1581_->pulls_data();
  }
  const bool clk_line = clk || drive_clk;
  bool data_line = data || drive_data;
  if (printer_) {
    // the printer (device 4) sees the others' pulls, then adds its own
    printer_->tick(atn, clk_line, c64_data || drive_data);
    data_line = c64_data || drive_data || printer_->pulls_data();
  }
  std::uint8_t in = 0xFF;
  if (clk_line) {
    in &= static_cast<std::uint8_t>(~0x40);
  }
  if (data_line) {
    in &= static_cast<std::uint8_t>(~0x80);
  }
  cia2_.set_port_a_input(in);
}

// ---- the SID ----

// Runs the SID up to cycle `to` (the cycles before an access: the access itself comes in its cycle, then that
// cycle is clocked with the rest).
void Machine::clock_sid(std::uint64_t to) {
  if (to <= sid_cycles_) {
    return;
  }
  const auto n = static_cast<unsigned>(to - sid_cycles_);
  sid_cycles_ = to;
  const int room = static_cast<int>(sid_audio_.size()) - sid_samples_;
  if (sid_->max_samples(n) <= room) {
    // the extra SIDs, clocked alike, make as many samples
    for (std::size_t i = 0; i < 2; ++i) {
      if (extra_sids_[i]) {
        (void)extra_sids_[i]->clock(n, extra_audio_[i].data() + sid_samples_);
      }
    }
    sid_samples_ += sid_->clock(n, sid_audio_.data() + sid_samples_);
  } else {
    for (std::size_t i = 0; i < 2; ++i) {
      if (extra_sids_[i]) {
        std::array<std::int16_t, 64> drop{};
        for (unsigned left = n; left > 0;) {
          const unsigned step = std::min(left, 1000u);
          (void)extra_sids_[i]->clock(step, drop.data());
          left -= step;
        }
      }
    }
    // (a frame longer than any the VIC makes: keep the SID in step, drop what doesn't fit)
    std::array<std::int16_t, 64> spill{};
    for (unsigned left = n; left > 0;) {
      const unsigned step = std::min(left, 1000u);
      const int made = sid_->clock(step, spill.data());
      left -= step;
      for (int i = 0; i < made && sid_samples_ < static_cast<int>(sid_audio_.size()); ++i) {
        sid_audio_[static_cast<std::size_t>(sid_samples_++)] = spill[static_cast<std::size_t>(i)];
      }
    }
  }
}

// ---- the cycle ----

void Machine::execute_frame() {
  input_read = false;
  sid_samples_ = 0;
  if (printer_) {
    printer_->clear_printed();
  }
  update_cia1_inputs();  // the frame's joysticks and keys on the lines (the light pen's too)
  const std::uint64_t start = cycles_;
  const std::uint32_t hz = cpu_hz();
  const auto mains = static_cast<std::uint32_t>(mains_hz());
  for (;;) {
    ++cycles_;
    if (cycles_ >= motor_due_) {
      motor_due_ = ~0ULL;
      motor_on_ = motor_line_;
      move_tape();
    }
    if (cycles_ >= next_tape_edge_ && deck.playing()) {
      tape_edge();
    }
    serial_bus();
    if (cart_) {
      cart_->tick();
      if (cart_->changed) {
        cartridge_changed();
      }
    }
    cia1_.tick();
    cia2_.tick();
    // the TOD pins: the power line's frequency
    tod_acc_ += mains;
    if (tod_acc_ >= hz) {
      tod_acc_ -= hz;
      cia1_.tod_pulse();
      cia2_.tod_pulse();
    }
    vic_.tick();
    // The interrupt lines reach the CPU a cycle late: the VIC-II's and the CIAs' timings (VirtualC64's) are for a
    // CPU that polls the lines as they stood the cycle before (its level and edge detectors), and this 6502
    // polls them as they stand (VICE's interrupt tests: 4 -> 19 of 39, its CIA tests 119 -> 153 of 188).
    const bool irq = vic_.irq() || cia1_.irq() || (reu_ && reu_->irq());
    const bool nmi = cia2_.irq() || restore_ || (cart_ && cart_->nmi());
    cpu_.set_irq(irq_line_);
    cpu_.set_nmi(nmi_line_);
    irq_line_ = irq;
    nmi_line_ = nmi;
    if (step_hook) {
      // an opcode fetch is a cycle with SYNC; a RDY stall repeats it, so the hook sees the instruction when the fetch
      // goes through (the CPU's instruction address isn't updated while the fetch is held)
      const bool starting = cpu_.sync() && !cpu_.rdy_pin();
      const std::uint16_t fetched = cpu_.address();
      cpu_.decode();
      if (starting) {
        if (cpu_.interrupting()) {
          hook_interrupt_ = true;
        } else {
          step_hook(fetched, hook_interrupt_);
          hook_interrupt_ = false;
        }
      }
    } else {
      cpu_.decode();
    }
    // the REU's DMA, between the CPU's decode and its access: while it has the bus the CPU's access is not made (a
    // read is held by RDY and made again; a write, which RDY can't hold, is lost)
    dma_cycle_ =
        reu_ && reu_->cycle(*this, vic_.ba_low() && !vic_.ba_fell_late(), vic_.ba_low(), vic_.sprite_ba_next());
    if (!dma_cycle_ || !cpu_.writing()) {
      cpu_.access();
    }
    // RDY for the CPU's next cycle: this cycle's BA. The 6502 holds a read when RDY is seen at the start of the
    // cycle after it (it repeats that read), so a read in the cycle BA falls goes through and the next one waits
    // (VICE's spritesteal: the read in cycle 54 (1-based) is not stolen by sprite 0's BA from 55).
    cpu_.set_rdy(vic_.ba_low() || (reu_ && reu_->holding()));  // (the REU's DMA holds the CPU too)
    if (vic_.take_frame_done()) {
      break;
    }
  }
  clock_sid(cycles_);
  last_frame_cycles_ = static_cast<std::int64_t>(cycles_ - start);
}

std::array<std::uint8_t, 2> Machine::pot_selected() const {
  // the port the 4066 switch connects (CIA1's PA6 port 1, PA7 port 2; both: the two pots in parallel, the lower
  // count; neither: nothing, $FF)
  const int select = cia1_.port_a() >> 6;
  std::array<std::uint8_t, 2> v{0xFF, 0xFF};
  for (std::size_t p = 0; p < 2; ++p) {
    if ((select & (1 << p)) != 0) {
      v[0] = std::min(v[0], paddles_[p][0]);
      v[1] = std::min(v[1], paddles_[p][1]);
    }
  }
  return v;
}

void Machine::pot_advance(std::uint64_t now) {
  // The SID's data sheet: the POT registers are updated every 512 cycles. Each round discharges the capacitors for
  // 256 cycles, then counts for 256 while they charge through the pots; the count is latched as the round ends.
  // The pots (and the select lines) are taken as counting starts; nothing changes them between calls.
  if (now <= pot_time_) {
    return;
  }
  if (now - pot_time_ > 1024) {
    pot_pending_ = pot_latch_ = pot_selected();  // (a whole round or more with the same pots)
    pot_time_ = now;
    return;
  }
  while (true) {
    const std::uint64_t phase = pot_time_ & 511;
    const std::uint64_t next = pot_time_ - phase + (phase < 256 ? 256 : 512);
    if (next > now) {
      break;
    }
    pot_time_ = next;
    if ((next & 511) == 256) {
      pot_pending_ = pot_selected();
    } else {
      pot_latch_ = pot_pending_;
    }
  }
  pot_time_ = now;
}

void Machine::set_paddles(int port, std::uint8_t x, std::uint8_t y) {
  pot_advance(cycles_);  // (the rounds so far with the knobs as they were)
  paddles_[static_cast<std::size_t>(port & 1)] = {x, y};
}

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("C64Machine", 5, [&] {
    ar.sync_vector("ram", ram_);
    ar.sync_array("color_ram", std::span(color_ram_));
    ar.sync("cpu_data", cpu_data_);
    ar.sync_array("matrix", std::span(matrix_));
    ar.sync("shift_lock", shift_lock_);
    ar.sync("restore", restore_);
    ar.sync_array("joystick", std::span(joystick_));
    ar.sync("cycles", cycles_);
    ar.sync("tod_acc", tod_acc_);
    ar.sync("last_frame_cycles", last_frame_cycles_);
    cpu_.sync_state(ar);
    port_.sync_state(ar);
    vic_.sync_state(ar);
    ar.section("cia1", 1, [&] { cia1_.sync_state(ar); });
    ar.section("cia2", 1, [&] { cia2_.sync_state(ar); });
    ar.sync("sid_cycles", sid_cycles_);
    ar.sync("play_down", play_down_);
    ar.sync("motor_on", motor_on_);
    if (ar.section_version() >= 4) {
      ar.sync("motor_line", motor_line_);
      ar.sync("motor_due", motor_due_);
    } else if (ar.is_reading()) {
      motor_line_ = motor_on_;  // (saved before the motor ran up and down)
      motor_due_ = ~0ULL;
    }
    if (ar.section_version() >= 5) {
      ar.sync_array("pot_latch", std::span(pot_latch_));
      ar.sync_array("pot_pending", std::span(pot_pending_));
      ar.sync("pot_time", pot_time_);
    } else if (ar.is_reading()) {
      pot_latch_ = pot_pending_ = {0xFF, 0xFF};  // (saved when a read gave the count at once)
      pot_time_ = cycles_;
    }
    ar.sync("tape_level", tape_level_);
    ar.sync("next_tape_edge", next_tape_edge_);
    deck.sync_state(ar);
    ar.sync("drive_acc", drive_acc_);
    ar.sync_array("debug", std::span(debug_));
    ar.sync_array("sid_regs", std::span(sid_regs_));
    // the cartridge's registers (the cartridge itself is media)
    bool has_cart = cart_.has_value();
    ar.sync("has_cart", has_cart);
    if (ar.is_reading() && has_cart != cart_.has_value()) {
      throw emu::StateError(has_cart ? "state: it was saved with a cartridge in, and none is in now"
                                     : "state: it was saved with no cartridge, and one is in now");
    }
    if (has_cart && cart_) {
      cart_->sync_state(ar);
      if (ar.is_reading()) {
        cartridge_changed();
      }
    }
    ar.sync("irq_line", irq_line_);
    ar.sync("nmi_line", nmi_line_);
    ar.sync("iec_port", iec_port_);
    if (drive1581_) {
      drive1581_->sync_state(ar);
    }
    if (drive1571_) {
      drive1571_->sync_state(ar);
    }
    if (reu_) {
      reu_->sync_state(ar);
    }
    if (georam_) {
      georam_->sync_state(ar);
    }
    if (drive_) {
      drive_->sync_state(ar);
    }
    if (printer_) {
      printer_->sync_state(ar);
    }
    sid_->sync_state(ar);
    for (std::size_t i = 0; i < 2; ++i) {
      if (extra_sids_[i]) {
        ar.section(i == 0 ? "sid2" : "sid3", 1, [&] {
          extra_sids_[i]->sync_state(ar);
          ar.sync_array("regs", std::span(extra_regs_[i]));
        });
      }
    }
    if (ar.is_reading()) {
      update_banking();
    }
  });
}

} // namespace vitrine::cores::c64
