// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) 1999-2016 Philip Kendall, Fredrick Meunier, Witold Filipczyk, Darren Salt
// Copyright (c) 2015 Stuart Brady, Adrien Destugues
// Derived from: Fuse @ be08653c4b
//               machines/tc2068.c, machines/tc2048.c, peripherals/scld.c (fuse-emulator.sourceforge.net)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/timex.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::zx {

namespace {

// The ports, all fully decoded by the SCLD (their low byte).
constexpr std::uint8_t kPortHorizontalSelect = 0xF4;
constexpr std::uint8_t kPortSoundRegister = 0xF5;
constexpr std::uint8_t kPortSoundData = 0xF6;
constexpr std::uint8_t kPortUla = 0xFE;
constexpr std::uint8_t kPortDisplayControl = 0xFF;

constexpr std::uint8_t kExromSelected = 0x80; // of the display control register

} // namespace

TimexMachine::TimexMachine(const MachineConfig& config)
    : SpectrumBase(config), has_dock_(config.type != MachineType::TimexTC2048) {
  if (has_dock_) {
    ay_->port_a_input = [this] { return joystick_pins(); };
    flash_trap_ = 0x0111; // the EXROM's LD-BYTES is at &00FC
  }
}

void TimexMachine::init_rom(std::span<const std::uint8_t> image) {
  constexpr std::size_t kHomeRomBytes = 0x4000;
  std::copy_n(image.begin(), std::min(image.size(), kHomeRomBytes), rom[0].begin());
  if (image.size() > kHomeRomBytes) {
    const auto exrom = image.subspan(kHomeRomBytes);
    std::copy_n(exrom.begin(), std::min(exrom.size(), TimexDock::kChunkBytes), rom[1].begin());
  }
  rebuild_memory_map();
}

TimexMachine::Mapped TimexMachine::mapped(std::uint16_t addr) {
  const auto index = static_cast<std::size_t>(addr >> 13);
  if (((horizontal_select_ >> index) & 1) != 0) {
    const bool exrom = (ula_->display_control & kExromSelected) != 0;
    if (auto* chunk = dock_.chunk(exrom ? TimexDock::Bank::Exrom : TimexDock::Bank::Dock, index)) {
      return {chunk->data.data(), chunk->writable};
    }
    if (exrom && has_dock_) {
      return {rom[1].data(),
              false}; // the 8K EXROM repeats in every chunk (its address lines above A12 are not decoded)
    }
    return {};
  }
  if (auto* chunk = dock_.chunk(TimexDock::Bank::Home, index)) {
    return {chunk->data.data(), chunk->writable};
  }
  const auto half = static_cast<std::size_t>(addr & 0x2000);
  if (addr < 0x4000) {
    return {rom[0].data() + half, false};
  }
  return {ram[static_cast<std::size_t>(addr >> 14) - 1].data() + half, true};
}

std::uint8_t TimexMachine::read_bus(std::uint16_t addr) {
  const auto chunk = mapped(addr);
  return chunk.bytes == nullptr ? std::uint8_t{0xFF} : chunk.bytes[addr & 0x1FFF];
}

void TimexMachine::write_bus(std::uint16_t addr, std::uint8_t value) {
  const auto chunk = mapped(addr);
  if (chunk.writable) {
    chunk.bytes[addr & 0x1FFF] = value;
  }
}

void TimexMachine::rebuild_memory_map() {
  SpectrumBase::rebuild_memory_map();
  if (horizontal_select_ != 0) {
    return; // (read_bus and write_bus, a chunk at a time)
  }
  for (std::size_t i = 0; i < TimexDock::kChunks; ++i) {
    if (dock_.chunk(TimexDock::Bank::Home, i) != nullptr) {
      return;
    }
  }
  read_map_ = {rom[0].data(), ram[0].data(), ram[1].data(), ram[2].data()};
  write_map_ = {nullptr, ram[0].data(), ram[1].data(), ram[2].data()};
  write_map_valid_ = true;
}

void TimexMachine::reset_line() {
  SpectrumBase::reset_line();
  horizontal_select_ = 0;
  set_display_control(0);
  rebuild_memory_map();
}

void TimexMachine::hard_reset() {
  horizontal_select_ = 0;
  set_display_control(0);
  dock_.power_on();
  SpectrumBase::hard_reset();
}

void TimexMachine::set_display_control(std::uint8_t value) {
  const bool other_bank = ((ula_->display_control ^ value) & kExromSelected) != 0;
  ula_->display_control = value;
  if (other_bank) {
    rebuild_memory_map();
  }
}

void TimexMachine::restore_timex(std::uint8_t horizontal_select, std::uint8_t display_control) {
  horizontal_select_ = horizontal_select;
  set_display_control(display_control);
  rebuild_memory_map();
}

// The joysticks on the AY's port A: active low, up, down, left and right on bits 0-3, fire on bit 7. A8 high in the
// port's address connects the left (player 1's) and A9 high the right, both at once if both are.
std::uint8_t TimexMachine::joystick_pins() const {
  int pressed = 0;
  for (const auto& joystick : joysticks_) {
    const bool left = joystick.type() == JoystickType::TimexLeft && (sound_port_ & 0x0100) != 0;
    const bool right = joystick.type() == JoystickType::TimexRight && (sound_port_ & 0x0200) != 0;
    if (left || right) {
      pressed |= joystick.line();
    }
  }
  return static_cast<std::uint8_t>(~pressed);
}

std::uint8_t TimexMachine::read_port(std::uint16_t port) {
  if (std::uint8_t mouse = 0; kempston_mouse_read(port, mouse)) [[unlikely]] {
    return mouse;
  }
  switch (port & 0xFF) {
  case kPortUla: {
    int result = 0xFF;
    (void)keyboard_.read_port(port, result);
    input_read_ = true;
    (void)tape_->read_port(port, result);
    return static_cast<std::uint8_t>(result);
  }
  case kPortDisplayControl:
    return ula_->display_control;
  case kPortHorizontalSelect:
    return horizontal_select_;
  case kPortSoundData:
    if (has_dock_) {
      if (ay_->selected_register() == 14) {
        input_read_ = true;
      }
      sound_port_ = port;
      return static_cast<std::uint8_t>(ay_->read());
    }
    break;
  default:
    break;
  }
  if (!has_dock_) {
    if (std::uint8_t sound = 0; ay_interface_read(port, sound)) [[unlikely]] {
      return sound;
    }
    if ((port & 0x0020) == 0) {
      // the TC2048's own Kempston port, decoded by A5 alone
      input_read_ = true;
      const auto* joystick = kempston();
      return joystick == nullptr ? std::uint8_t{0} : static_cast<std::uint8_t>(joystick->line());
    }
  }
  return 0xFF; // no floating bus: the SCLD keeps the display RAM's data off the CPU's bus
}

void TimexMachine::write_port(std::uint16_t port, std::uint8_t value) {
  switch (port & 0xFF) {
  case kPortUla:
    last_fe = value;
    last_ula_out_byte = value;
    ula_out(port, value);
    return;
  case kPortDisplayControl:
    set_display_control(value);
    return;
  case kPortHorizontalSelect:
    horizontal_select_ = value;
    rebuild_memory_map();
    return;
  case kPortSoundRegister:
    if (has_dock_) {
      ay_->select_register(value & 0x0F);
      return;
    }
    break;
  case kPortSoundData:
    if (has_dock_) {
      ay_data_write(value);
      return;
    }
    break;
  default:
    break;
  }
  if (!has_dock_) {
    (void)ay_interface_write(port, value);
  }
}

void TimexMachine::sync_model_state(emu::StateArchive& ar) {
  ar.section("Timex", 1, [&] {
    ar.sync("horizontal_select", horizontal_select_);
    ar.sync("display_control", ula_->display_control);
    dock_.sync_state(ar);
  });
}

std::unique_ptr<SpectrumBase> make_timex_machine(const MachineConfig& config) {
  return std::make_unique<TimexMachine>(config);
}

} // namespace vitrine::cores::zx
