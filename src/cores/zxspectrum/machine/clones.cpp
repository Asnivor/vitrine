// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2013 Cesar Hernandez Bano
// Derived from: ZEsarUX @ f5066dbb53 operaciones.c, ula.c, cores/core_spectrum.c, machines/didaktikgama.c
//               (github.com/chernandezba/zesarux)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/clones.h"

#include "cores/zxspectrum/machine/didaktik_m.h"
#include "cores/zxspectrum/machine/net_random.h"

#include <algorithm>

namespace vitrine::cores::zx {

namespace {

constexpr std::uint8_t kPortKempston = 0x1F;

// The Gama's 8255, by the port's low byte.
constexpr std::uint8_t kPortPpiA = 0x1F;
constexpr std::uint8_t kPortPpiB = 0x3F;
constexpr std::uint8_t kPortPpiC = 0x5F;
constexpr std::uint8_t kPortPpiControl = 0x7F;

constexpr bool is_ppi_port(std::uint16_t port) {
  const auto low = static_cast<std::uint8_t>(port);
  return low == kPortPpiA || low == kPortPpiB || low == kPortPpiC || low == kPortPpiControl;
}

constexpr int ppi_register(std::uint16_t port) { return (port >> 5) & 3; }

} // namespace

// ---- a 48K ----

void Clone48::init_rom(std::span<const std::uint8_t> image) {
  std::copy_n(image.begin(), std::min(image.size(), rom[0].size()), rom[0].begin());
  rebuild_memory_map();
}

std::uint8_t Clone48::read_bus(std::uint16_t addr) {
  const auto index = static_cast<std::size_t>(addr & 0x3FFF);
  const int page = addr >> 14;
  return page == 0 ? rom[0][index] : ram[bank_at(page)][index];
}

void Clone48::write_bus(std::uint16_t addr, std::uint8_t value) {
  const int page = addr >> 14;
  if (page != 0) {
    ram[bank_at(page)][static_cast<std::size_t>(addr & 0x3FFF)] = value;
  }
}

void Clone48::rebuild_memory_map() {
  SpectrumBase::rebuild_memory_map();
  read_map_ = {rom[0].data(), ram[bank_at(1)].data(), ram[bank_at(2)].data(), ram[bank_at(3)].data()};
  write_map_ = {nullptr, ram[bank_at(1)].data(), ram[bank_at(2)].data(), ram[bank_at(3)].data()};
  write_map_valid_ = true;
}

void Clone48::hard_reset() {
  SpectrumBase::hard_reset();
  // the same screen of noise at every power-on as the 48K has here
  constexpr std::size_t kScreenBytes = 6912;
  NetRandom random(4);
  for (std::size_t i = 0; i < kScreenBytes; ++i) {
    ram[0][i] = static_cast<std::uint8_t>(random.next(255));
  }
}

std::uint8_t Clone48::read_port(std::uint16_t port) {
  if (std::uint8_t mouse = 0; kempston_mouse_read(port, mouse)) [[unlikely]] {
    return mouse;
  }
  if (std::uint8_t fuller = 0; fuller_read(port, fuller)) [[unlikely]] {
    return fuller;
  }
  if (std::uint8_t sound = 0; ay_interface_read(port, sound)) [[unlikely]] {
    return sound;
  }
  int result = 0xFF;
  if ((port & 0xFF) == kPortKempston) {
    input_read_ = true;
    if (const auto* joystick = kempston()) {
      return static_cast<std::uint8_t>(joystick->line());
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

void Clone48::write_port(std::uint16_t port, std::uint8_t value) {
  (void)ay_interface_write(port, value);
  if ((port & 0x0001) != 0) {
    return;
  }
  last_fe = value;
  last_ula_out_byte = value;
  ula_out(port, value);
}

// ---- the Inves Spectrum+ ----

std::uint8_t& InvesSpectrum::ram_at(std::uint16_t addr) {
  const int page = addr >> 14;
  return ram[page == 0 ? kHiddenBank : bank_at(page)][static_cast<std::size_t>(addr & 0x3FFF)];
}

void InvesSpectrum::write_bus(std::uint16_t addr, std::uint8_t value) { ram_at(addr) = value; }

void InvesSpectrum::rebuild_memory_map() {
  Clone48::rebuild_memory_map();
  write_map_[0] = ram[kHiddenBank].data();
}

// The RAM comes up as &FF and &00 by turns. It matters under the ROM, whose even bytes mask the even ports.
void InvesSpectrum::fill_ram() {
  for (std::size_t bank = 0; bank <= kHiddenBank; ++bank) {
    for (std::size_t i = 0; i < ram[bank].size(); ++i) {
      ram[bank][i] = (i & 1) == 0 ? 0xFF : 0x00;
    }
  }
}

void InvesSpectrum::hard_reset() {
  SpectrumBase::hard_reset();
  fill_ram();
}

void InvesSpectrum::soft_reset() {
  SpectrumBase::soft_reset();
  fill_ram();
}

// Accepting an interrupt writes &FF to the byte that I and R address: a game with its IM 2 table there loses it.
// (R as it stands after the acknowledge.)
void InvesSpectrum::on_interrupt() {
  const int refresh = cpu_.Regs[Cpu::R];
  const int stepped = (refresh & 0x80) | ((refresh + 1) & 0x7F);
  ram_at(static_cast<std::uint16_t>((cpu_.Regs[Cpu::I] << 8) | stepped)) = 0xFF;
}

// Nothing but the joystick, at every port with A5 low, and the ULA drives the bus: no floating bus. Where both
// answer, their outputs AND.
std::uint8_t InvesSpectrum::read_port(std::uint16_t port) {
  if (std::uint8_t mouse = 0; kempston_mouse_read(port, mouse)) [[unlikely]] {
    return mouse;
  }
  if (std::uint8_t sound = 0; ay_interface_read(port, sound)) [[unlikely]] {
    return sound;
  }
  int result = 0xFF;
  if ((port & 0x0001) == 0) {
    (void)keyboard_.read_port(port, result);
    input_read_ = true;
    (void)tape_->read_port(port, result);
  }
  if ((port & 0x0020) == 0) {
    input_read_ = true;
    if (const auto* joystick = kempston()) {
      result &= joystick->line();
    }
  }
  return static_cast<std::uint8_t>(result);
}

// An OUT to the ULA also reads the RAM at the port's address, and the two bytes AND on the bus. The border shows the
// byte as written for a T-state first. The speaker follows MIC exclusive-or EAR, where the ULA mixes them.
void InvesSpectrum::write_port(std::uint16_t port, std::uint8_t value) {
  (void)ay_interface_write(port, value);
  if ((port & 0x0001) != 0) {
    return;
  }
  const auto masked = static_cast<std::uint8_t>(value & ram_at(port));
  last_fe = masked;
  last_ula_out_byte = masked;
  if (((value ^ masked) & BORDER_BIT) != 0) {
    ula_->flash_border(value & BORDER_BIT);
  }
  ula_->border_color = masked & BORDER_BIT;
  const bool ear = (masked & EAR_BIT) != 0;
  const bool mic = (masked & 0x08) != 0;
  beeper_.set_level(synth_, static_cast<std::uint32_t>(current_frame_cycle()), ear != mic);
  tape_->write_port(port, masked);
}

// ---- the Didaktik Gama ----

void DidaktikGama::reset_ppi() {
  ppi_.reset();
  page_upper_banks();
}

void DidaktikGama::reset_line() {
  SpectrumBase::reset_line();
  reset_ppi();
}

void DidaktikGama::hard_reset() {
  reset_ppi();
  Clone48::hard_reset();
}

void DidaktikGama::soft_reset() {
  reset_ppi();
  SpectrumBase::soft_reset();
}

// PC0 chooses the 32K at &8000. A resistor holds it low, for the first, while port C's lower half is an input.
void DidaktikGama::page_upper_banks() {
  const bool second = !ppi_.dir_cl_input() && (ppi_.port_c_latch() & 1) != 0;
  const std::size_t banks = second ? kSecondUpperBank : kFirstUpperBank;
  if (banks != upper_banks_at) {
    upper_banks_at = banks;
    rebuild_memory_map();
  }
}

// A Kempston joystick plugs into port A. With nothing there the pins read low.
int DidaktikGama::ppi_port_a_input() {
  input_read_ = true;
  const auto* joystick = kempston();
  return joystick == nullptr ? 0 : joystick->line();
}

std::uint8_t DidaktikGama::read_port(std::uint16_t port) {
  if (is_ppi_port(port)) {
    // (the MHB8255A's control register can't be read)
    const int chosen = ppi_register(port);
    return chosen == 3 ? std::uint8_t{0xFF} : static_cast<std::uint8_t>(ppi_.read(chosen));
  }
  return Clone48::read_port(port);
}

void DidaktikGama::write_port(std::uint16_t port, std::uint8_t value) {
  if (is_ppi_port(port)) {
    ppi_.write(ppi_register(port), value);
    page_upper_banks();
    return;
  }
  Clone48::write_port(port, value);
}

void DidaktikGama::sync_model_state(emu::StateArchive& ar) {
  ar.section("didaktik_gama", 1, [&] { ppi_.sync_state(ar); });
  if (ar.is_reading()) {
    page_upper_banks();
  }
}

std::unique_ptr<SpectrumBase> make_clone_machine(const MachineConfig& config) {
  switch (config.type) {
  case MachineType::InvesPlus: return std::make_unique<InvesSpectrum>(config);
  case MachineType::DidaktikGama: return std::make_unique<DidaktikGama>(config);
  case MachineType::DidaktikM: return std::make_unique<DidaktikM>(config);
  case MachineType::DidaktikKompakt: return std::make_unique<DidaktikKompakt>(config);
  default: return std::make_unique<Clone48>(config);
  }
}

} // namespace vitrine::cores::zx
