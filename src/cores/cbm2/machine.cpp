// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Commodore CBM-II board: the 6509's 20-bit address space, the memory banks, the I/O chips and the
// two video paths (the 6845's 80-column text and the P500's VIC-II). See docs/cbm2.md.

#include "cores/cbm2/machine.h"

#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/video/vic2/vic2_palette.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace vitrine::cores::cbm2 {

namespace {

constexpr std::uint32_t kBlack = 0xFF000000;

constexpr std::uint32_t kCrtcBorderX = 24;
constexpr std::uint32_t kCrtcWidth = 768;
constexpr std::uint32_t kCrtcMarginY = 20;

int blank_lines(const devices::Vic2& vic) {
  return (vic.vblank_last() - vic.vblank_first() + 1 + vic.lines_per_frame()) % vic.lines_per_frame();
}

} // namespace

const Model& find_model(std::string_view id) {
  for (const auto& model : kModels) {
    if (id == model.id) {
      return model;
    }
  }
  throw std::runtime_error("Unknown CBM-II model: " + std::string(id));
}

std::uint8_t CpuLink::read20(std::uint32_t address) { return machine->read20(address); }
void CpuLink::write20(std::uint32_t address, std::uint8_t value) { machine->write20(address, value); }

Machine::Machine(const Model& model, Roms roms, IeeeDrive* ieee)
    : model_(model), ieee_(ieee), link_{this},
      cpu_(link_, devices::M6502Variant::Nmos6509), cia_(devices::Cia6526::Model::Mos6526) {
  p500_ = model_.p500;
  ram_.assign(static_cast<std::size_t>(model_.ram_kb) * 1024, 0);
  basic_rom_.assign(0x4000, 0xFF);
  char_rom_.assign(0x1000, 0xFF);
  if (roms.basic_lo.size() == 0x2000) {
    std::ranges::copy(roms.basic_lo, basic_rom_.begin());
  }
  if (roms.basic_hi.size() == 0x2000) {
    std::ranges::copy(roms.basic_hi, basic_rom_.begin() + 0x2000);
  }
  if (roms.kernal.size() == 0x2000) {
    std::ranges::copy(roms.kernal, kernal_rom_.begin());
  }
  if (roms.charom.size() == 0x1000) {
    std::ranges::copy(roms.charom, char_rom_.begin());
  }

  if (p500_) {
    cpu_hz_ = model_.pal_vic ? 985'248 : 1'022'727;
  } else {
    cpu_hz_ = 2'000'000;
  }
  tod_hz_ = model_.ntsc ? 60 : 50;

  if (p500_) {
    const auto revision = model_.pal_vic ? devices::Vic2Revision::Pal6569R3 : devices::Vic2Revision::Ntsc6567R8;
    vic_ = std::make_unique<devices::Vic2>(revision);
    palette_ = devices::vic2_rgb_palette(revision);
    if (model_.pal_vic) {
      vic_window_x_ = 88;
      vic_window_w_ = 404;
    } else {
      vic_window_x_ = 80;
      vic_window_w_ = 420;
    }
    vic_visible_h_ = vic_->lines_per_frame() - blank_lines(*vic_);
    picture_w_ = vic_window_w_;
    picture_h_ = vic_visible_h_;
    virtual_w_ = picture_h_ * 4 / 3;
    virtual_h_ = picture_h_;
    frame_cycles_ = static_cast<std::uint64_t>(vic_->cycles_per_line()) *
                    static_cast<std::uint64_t>(vic_->lines_per_frame());
  } else {
    crtc_ = std::make_unique<Crtc>(Crtc::Type::Type2, *this);
    const int chars = model_.hp ? 109 : model_.ntsc ? 127 : 128;
    const int lines = model_.hp ? 367 : model_.ntsc ? 262 : 313;
    frame_cycles_ = static_cast<std::uint64_t>(chars) * static_cast<std::uint64_t>(lines);
    const int row_height = model_.hp ? 14 : 8;
    picture_w_ = static_cast<int>(kCrtcWidth);
    picture_h_ = 25 * row_height + 2 * static_cast<int>(kCrtcMarginY);
    virtual_w_ = picture_w_;
    virtual_h_ = picture_w_ * 3 / 4;
  }
  max_frame_cycles_ = frame_cycles_;

  devices::Sid::Config sid_config;
  sid_config.chip = devices::Sid::Chip::Mos6581;
  sid_config.clock_hz = static_cast<double>(cpu_hz_);
  sid_config.sample_rate = static_cast<int>(emu::kAudioSampleRate);
  sid_ = std::make_unique<devices::Sid>(sid_config);
  sid_audio_.assign(
      static_cast<std::size_t>(sid_->max_samples(static_cast<unsigned>(2 * max_frame_cycles_ + 4096))) + 64, 0);
  audio_.assign(sid_audio_.size() * 2, 0);
  picture_.assign(static_cast<std::size_t>(picture_w_) * static_cast<std::size_t>(picture_h_), kBlack);
  printed_.reserve(devices::Mos6551::kSentRoom);

  setup_devices();
  set_callbacks();
  power_on();
}

Machine::~Machine() = default;

void Machine::setup_devices() {
  cia_.set_model(devices::Cia6526::Model::Mos6526);
  if (vic_) {
    devices::Vic2Bus bus;
    bus.ram = ram_.data();
    bus.char_rom = char_rom_.data();
    bus.color_ram = color_ram_.data();
    bus.cpu_data = &cpu_data_;
    bus.video_read = &Machine::vic_read_thunk;
    bus.video_read_context = this;
    vic_->set_bus(bus);
  }
}

void Machine::set_callbacks() {
  tpi1_.in_pa = [this] { return tpi1_pa_r(); };
  tpi1_.in_pb = [this] { return tpi1_pb_r(); };
  tpi1_.out_pb = [this](std::uint8_t value) { tpi1_pb_w(value); };
  tpi1_.out_ca = [this](bool level) { tpi1_ca_w(level); };
  if (p500_) {
    tpi1_.out_cb = [this](bool level) { tpi1_cb_w(level); };
  }
  tpi2_.out_pa = [this](std::uint8_t value) { tpi2_pa_ = value; };
  tpi2_.out_pb = [this](std::uint8_t value) { tpi2_pb_ = value; };
  tpi2_.in_pc = [this] { return tpi2_pc_r(); };
  if (p500_) {
    tpi2_.out_pc = [this](std::uint8_t value) { tpi2_pc_w(value); };
  }
}

void Machine::power_on() {
  std::ranges::fill(ram_, std::uint8_t{0});
  buffer_ram_.fill(0);
  extbuf_ram_.fill(0);
  video_ram_.fill(0);
  color_ram_.fill(0);
  cycles_ = 0;
  sid_cycles_ = 0;
  sid_samples_ = 0;
  std::ranges::fill(sid_audio_, std::int16_t{0});
  cpu_.power_on();
  tpi1_.reset();
  tpi2_.reset();
  tpi2_pa_ = 0;
  tpi2_pb_ = 0;
  cia_.reset();
  acia_.reset();
  sid_->reset();
  sid_->set_paddles(0xFF, 0xFF);
  if (crtc_) {
    crtc_->hard_reset();
  }
  if (vic_) {
    vic_->power_on();
  }
  reset_board_state();
  update_ieee();
}

void Machine::reset() {
  cpu_.reset_now();
  tpi1_.set_pc_line(1, true);
  tpi1_.set_pc_line(2, true);
  tpi1_.set_pc_line(3, true);
  tpi1_.set_pc_line(4, true);
  cia_.reset();
  acia_.reset();
  sid_->reset();
  if (crtc_) {
    crtc_->reset();
  }
  if (vic_) {
    vic_->power_on();
  }
  reset_board_state();
  update_ieee();
}

void Machine::set_printer(bool enabled) {
  printer_enabled_ = enabled;
  acia_.set_cts(!enabled);
  acia_.set_dsr(false);
  acia_.set_dcd(false);
}

void Machine::reset_board_state() {
  dramon_ = true;
  busen1_ = true;
  busy2_ = true;
  graphics_ = true;
  if (p500_) {
    statvid_ = true;
    vicdotsel_ = true;
    vicbnksel_ = 3;
    cpu_data_ = 0;
  }
  todclk_ = false;
  refreshed_ = cycles_;
  tod_acc_ = cpu_hz_;
  polled_ = false;
  interrupt_entry_ = false;
  row_ma_ = 0;
  bus_ren_ = bus_atn_ = bus_dav_ = bus_eoi_ = bus_ndac_ = bus_nrfd_ = true;
  bus_data_ = 0xFF;
  cia_.set_port_a_input(0xFF);
  cia_.set_port_b_input(0xFF);
}

void Machine::set_input(const MachineInput& input) {
  key_columns_ = input.key_columns;
  shift_lock_ = input.shift_lock;
  joystick_ = input.joystick;
}

Rational Machine::refresh_rate() const {
  return Rational{static_cast<std::uint64_t>(cpu_hz_), frame_cycles_};
}

void Machine::mount_disk(Disk* disk) {
  if (ieee_) {
    ieee_->mount(disk);
  }
}

void Machine::rebind_disk(Disk* disk) {
  if (ieee_) {
    ieee_->rebind(disk);
  }
}

void Machine::sync_ieee(emu::StateArchive& ar) {
  if (ieee_) {
    ieee_->sync_state(ar);
  }
}

// ---- memory decoding ----

std::uint8_t Machine::system_peek(std::uint16_t offset) const {
  if (offset < 0x0800) {
    return buffer_ram_[offset];
  }
  if (offset < 0x1000) {
    return extbuf_ram_[offset - 0x0800];
  }
  if (offset >= 0x8000 && offset < 0xC000) {
    return basic_rom_[offset - 0x8000];
  }
  if (offset >= 0xD000 && offset < 0xD800) {
    return video_ram_[offset & 0x7FF];
  }
  if (offset >= 0xD800 && offset < 0xD900) {
    if (crtc_) {
      return (offset & 1) == 0 ? crtc_->status_read() : static_cast<std::uint8_t>(crtc_->read_data());
    }
    return 0xFF;
  }
  if (offset >= 0xDA00 && offset < 0xDB00) {
    return sid_->peek(offset & 0x1F);
  }
  if (offset >= 0xDC00 && offset < 0xDD00) {
    return cia_.peek(offset & 0x0F);
  }
  if (offset >= 0xDD00 && offset < 0xDE00) {
    return acia_.peek(offset & 3);
  }
  if (offset >= 0xDE00 && offset < 0xDF00) {
    return tpi1_.peek(offset & 7);
  }
  if (offset >= 0xDF00 && offset < 0xE000) {
    return tpi2_.peek(offset & 7);
  }
  if (offset >= 0xE000) {
    return kernal_rom_[offset - 0xE000];
  }
  return 0xFF;
}

std::uint8_t Machine::system_read(std::uint16_t offset) {
  if (offset < 0x0800) {
    return buffer_ram_[offset];
  }
  if (offset < 0x1000) {
    return extbuf_ram_[offset - 0x0800];
  }
  if (offset >= 0x8000 && offset < 0xC000) {
    return basic_rom_[offset - 0x8000];
  }
  if (offset >= 0xD000 && offset < 0xD800) {
    return video_ram_[offset & 0x7FF];
  }
  if (offset >= 0xD800 && offset < 0xD900) {
    if (crtc_) {
      return (offset & 1) == 0 ? crtc_->status_read() : static_cast<std::uint8_t>(crtc_->read_data());
    }
    return 0xFF;
  }
  if (offset >= 0xDA00 && offset < 0xDB00) {
    clock_sid(cycles_ > 0 ? cycles_ - 1 : 0);
    return sid_->read(offset & 0x1F);
  }
  if (offset >= 0xDC00 && offset < 0xDD00) {
    return cia_.read(offset & 0x0F);
  }
  if (offset >= 0xDD00 && offset < 0xDE00) {
    return acia_.read(offset & 3);
  }
  if (offset >= 0xDE00 && offset < 0xDF00) {
    return tpi1_.read(offset & 7);
  }
  if (offset >= 0xDF00 && offset < 0xE000) {
    if ((offset & 7) == 2) {
      polled_ = true;
    }
    return tpi2_.read(offset & 7);
  }
  if (offset >= 0xE000) {
    return kernal_rom_[offset - 0xE000];
  }
  return 0xFF;
}

void Machine::system_write(std::uint16_t offset, std::uint8_t value) {
  if (offset < 0x0800) {
    buffer_ram_[offset] = value;
    return;
  }
  if (offset < 0x1000) {
    extbuf_ram_[offset - 0x0800] = value;
    return;
  }
  if (offset >= 0x8000 && offset < 0xC000) {
    return;
  }
  if (offset >= 0xD000 && offset < 0xD800) {
    video_ram_[offset & 0x7FF] = value;
    return;
  }
  if (offset >= 0xD800 && offset < 0xD900) {
    if (crtc_) {
      if ((offset & 1) == 0) {
        crtc_->write_index(value);
      } else {
        crtc_->write_data(value);
      }
    }
    return;
  }
  if (offset >= 0xDA00 && offset < 0xDB00) {
    clock_sid(cycles_ > 0 ? cycles_ - 1 : 0);
    sid_->write(offset & 0x1F, value);
    return;
  }
  if (offset >= 0xDC00 && offset < 0xDD00) {
    cia_.write(offset & 0x0F, value);
    return;
  }
  if (offset >= 0xDD00 && offset < 0xDE00) {
    acia_.write(offset & 3, value);
    if (printer_enabled_ && (offset & 3) == 0 && printed_.size() < printed_.capacity()) {
      printed_.push_back(value);
    }
    return;
  }
  if (offset >= 0xDE00 && offset < 0xDF00) {
    tpi1_.write(offset & 7, value);
    return;
  }
  if (offset >= 0xDF00 && offset < 0xE000) {
    tpi2_.write(offset & 7, value);
    return;
  }
}

bool Machine::p500_ram_mapped(std::uint32_t address) const {
  if (!dramon_) {
    return false;
  }
  if (address < 0x10000) {
    return address < ram_.size();
  }
  if (address < 0x40000) {
    return ram_.size() > 0x20000 ? address < ram_.size() : address < 0x20000;
  }
  return false;
}

std::uint8_t Machine::p500_peek(std::uint32_t address) const {
  if (address < 0x10000) {
    return address < ram_.size() ? ram_[address] : 0xFF;
  }
  if (address < 0x40000) {
    return p500_ram_mapped(address) ? ram_[address] : 0xFF;
  }
  if (address >= 0xF0000 && address < 0xF0800) {
    return buffer_ram_[address - 0xF0000];
  }
  if (address >= 0xF8000 && address < 0xFC000) {
    return basic_rom_[address - 0xF8000];
  }
  if (address >= 0xFC000 && address < 0xFD000) {
    return char_rom_[address - 0xFC000];
  }
  if (address >= 0xFD000 && address < 0xFD400) {
    return video_ram_[address - 0xFD000];
  }
  if (address >= 0xFD400 && address < 0xFD800) {
    return color_ram_[address - 0xFD400];
  }
  if (address >= 0xFD800 && address < 0xFD900) {
    return vic_ ? vic_->peek(static_cast<int>(address & 0x3F)) : 0xFF;
  }
  if (address >= 0xFDA00 && address < 0xFDB00) {
    return sid_->peek(address & 0x1F);
  }
  if (address >= 0xFDC00 && address < 0xFDD00) {
    return cia_.peek(address & 0x0F);
  }
  if (address >= 0xFDD00 && address < 0xFDE00) {
    return acia_.peek(address & 3);
  }
  if (address >= 0xFDE00 && address < 0xFDF00) {
    return tpi1_.peek(address & 7);
  }
  if (address >= 0xFDF00 && address < 0xFE000) {
    return tpi2_.peek(address & 7);
  }
  if (address >= 0xFE000) {
    return kernal_rom_[address - 0xFE000];
  }
  return 0xFF;
}

std::uint8_t Machine::p500_read(std::uint32_t address) {
  if (address < 0x10000) {
    return address < ram_.size() ? ram_[address] : 0xFF;
  }
  if (address < 0x40000) {
    return p500_ram_mapped(address) ? ram_[address] : 0xFF;
  }
  if (address >= 0xF0000 && address < 0xF0800) {
    return buffer_ram_[address - 0xF0000];
  }
  if (address >= 0xF8000 && address < 0xFC000) {
    return basic_rom_[address - 0xF8000];
  }
  if (address >= 0xFC000 && address < 0xFD000) {
    return char_rom_[address - 0xFC000];
  }
  if (address >= 0xFD000 && address < 0xFD400) {
    return video_ram_[address - 0xFD000];
  }
  if (address >= 0xFD400 && address < 0xFD800) {
    return color_ram_[address - 0xFD400];
  }
  if (address >= 0xFD800 && address < 0xFD900) {
    return vic_ ? vic_->read(static_cast<int>(address & 0x3F)) : 0xFF;
  }
  if (address >= 0xFDA00 && address < 0xFDB00) {
    clock_sid(cycles_ > 0 ? cycles_ - 1 : 0);
    return sid_->read(address & 0x1F);
  }
  if (address >= 0xFDC00 && address < 0xFDD00) {
    return cia_.read(address & 0x0F);
  }
  if (address >= 0xFDD00 && address < 0xFDE00) {
    return acia_.read(address & 3);
  }
  if (address >= 0xFDE00 && address < 0xFDF00) {
    return tpi1_.read(address & 7);
  }
  if (address >= 0xFDF00 && address < 0xFE000) {
    if ((address & 7) == 2) {
      polled_ = true;
    }
    return tpi2_.read(address & 7);
  }
  if (address >= 0xFE000) {
    return kernal_rom_[address - 0xFE000];
  }
  return 0xFF;
}

void Machine::p500_write(std::uint32_t address, std::uint8_t value) {
  if (address < 0x10000) {
    if (address < ram_.size()) {
      ram_[address] = value;
    }
    return;
  }
  if (address < 0x40000) {
    if (p500_ram_mapped(address)) {
      ram_[address] = value;
    }
    return;
  }
  if (address >= 0xF0000 && address < 0xF0800) {
    buffer_ram_[address - 0xF0000] = value;
    return;
  }
  if (address >= 0xFD000 && address < 0xFD400) {
    video_ram_[address - 0xFD000] = value;
    return;
  }
  if (address >= 0xFD400 && address < 0xFD800) {
    color_ram_[address - 0xFD400] = static_cast<std::uint8_t>(value & 0x0F);
    return;
  }
  if (address >= 0xFD800 && address < 0xFD900) {
    if (vic_) {
      vic_->write(static_cast<int>(address & 0x3F), value);
    }
    return;
  }
  if (address >= 0xFDA00 && address < 0xFDB00) {
    clock_sid(cycles_ > 0 ? cycles_ - 1 : 0);
    sid_->write(address & 0x1F, value);
    return;
  }
  if (address >= 0xFDC00 && address < 0xFDD00) {
    cia_.write(address & 0x0F, value);
    return;
  }
  if (address >= 0xFDD00 && address < 0xFDE00) {
    acia_.write(address & 3, value);
    if (printer_enabled_ && (address & 3) == 0 && printed_.size() < printed_.capacity()) {
      printed_.push_back(static_cast<std::uint8_t>(value));
    }
    return;
  }
  if (address >= 0xFDE00 && address < 0xFDF00) {
    tpi1_.write(address & 7, value);
    return;
  }
  if (address >= 0xFDF00 && address < 0xFE000) {
    tpi2_.write(address & 7, value);
    return;
  }
}

std::uint8_t Machine::read20(std::uint32_t address) {
  if (p500_) {
    if (vic_ && vic_->owns_phi2()) {
      return cpu_data_;
    }
    if (vic_ && vic_->ba_low()) {
      return p500_peek(address);
    }
    const std::uint8_t value = p500_read(address);
    if (ram_hook_ && !cpu_.sync() &&
        ((address < 0x10000) ||
         (address >= 0x10000 && address < 0x40000 && p500_ram_mapped(address)) ||
         (address >= 0xF0000 && address < 0xF0800) || (address >= 0xFD000 && address < 0xFD800))) {
      ram_hook_(address & 0xFFFF, false);
    }
    cpu_data_ = value;
    return value;
  }
  const std::uint8_t bank = static_cast<std::uint8_t>((address >> 16) & 0x0F);
  const std::uint16_t offset = static_cast<std::uint16_t>(address & 0xFFFF);
  if (busen1_) {
    if (bank == 0x0F) {
      const std::uint8_t value = system_read(offset);
      if (ram_hook_ && !cpu_.sync() && (offset < 0x1000 || (offset >= 0xD000 && offset < 0xD800))) {
        ram_hook_(offset, false);
      }
      return value;
    }
    if (bank >= 1 && bank <= 4) {
      const std::size_t index = (static_cast<std::size_t>(bank - 1) << 16) + offset;
      if (index < ram_.size()) {
        if (ram_hook_ && !cpu_.sync()) {
          ram_hook_(offset, false);
        }
        return ram_[index];
      }
    }
    return 0xFF;
  }
  const std::uint8_t value = system_read(offset);
  if (ram_hook_ && !cpu_.sync() && (offset < 0x1000 || (offset >= 0xD000 && offset < 0xD800))) {
    ram_hook_(offset, false);
  }
  return value;
}

void Machine::write20(std::uint32_t address, std::uint8_t value) {
  if (p500_) {
    p500_write(address, value);
    if (ram_hook_ &&
        ((address < 0x10000) ||
         (address >= 0x10000 && address < 0x40000 && p500_ram_mapped(address)) ||
         (address >= 0xF0000 && address < 0xF0800) || (address >= 0xFD000 && address < 0xFD800))) {
      ram_hook_(address & 0xFFFF, true);
    }
    cpu_data_ = value;
    return;
  }
  const std::uint8_t bank = static_cast<std::uint8_t>((address >> 16) & 0x0F);
  const std::uint16_t offset = static_cast<std::uint16_t>(address & 0xFFFF);
  if (busen1_) {
    if (bank == 0x0F) {
      if (offset >= 0xD800 && offset < 0xE000 && port_hook_) {
        port_hook_(offset, value);
      }
      if (ram_hook_ && (offset < 0x1000 || (offset >= 0xD000 && offset < 0xD800))) {
        ram_hook_(offset, true);
      }
      system_write(offset, value);
      return;
    }
    if (bank >= 1 && bank <= 4) {
      const std::size_t index = (static_cast<std::size_t>(bank - 1) << 16) + offset;
      if (index < ram_.size()) {
        if (ram_hook_) {
          ram_hook_(offset, true);
        }
        ram_[index] = value;
      }
    }
    return;
  }
  if (offset >= 0xD800 && offset < 0xE000 && port_hook_) {
    port_hook_(offset, value);
  }
  if (ram_hook_ && (offset < 0x1000 || (offset >= 0xD000 && offset < 0xD800))) {
    ram_hook_(offset, true);
  }
  system_write(offset, value);
}

std::uint8_t Machine::peek_cpu(std::uint16_t address) const {
  if (address == 0x0000) {
    return cpu_.bank_i();
  }
  if (address == 0x0001) {
    return cpu_.bank_y();
  }
  const std::uint32_t physical =
      static_cast<std::uint32_t>(address) | (static_cast<std::uint32_t>(cpu_.bank_i() & 0x0F) << 16);
  if (p500_) {
    return p500_peek(physical);
  }
  const std::uint8_t bank = static_cast<std::uint8_t>((physical >> 16) & 0x0F);
  const std::uint16_t offset = static_cast<std::uint16_t>(physical & 0xFFFF);
  if (busen1_) {
    if (bank == 0x0F) {
      return system_peek(offset);
    }
    if (bank >= 1 && bank <= 4) {
      const std::size_t index = (static_cast<std::size_t>(bank - 1) << 16) + offset;
      return index < ram_.size() ? ram_[index] : 0xFF;
    }
    return 0xFF;
  }
  return system_peek(offset);
}

void Machine::poke_cpu(std::uint16_t address, std::uint8_t value) {
  if (address == 0x0000 || address == 0x0001) {
    return;
  }
  const std::uint32_t physical =
      static_cast<std::uint32_t>(address) | (static_cast<std::uint32_t>(cpu_.bank_i() & 0x0F) << 16);
  if (p500_) {
    if (physical < 0x10000 && physical < ram_.size()) {
      ram_[physical] = value;
    } else if (physical >= 0x10000 && physical < 0x40000 && p500_ram_mapped(physical)) {
      ram_[physical] = value;
    } else if (physical >= 0xF0000 && physical < 0xF0800) {
      buffer_ram_[physical - 0xF0000] = value;
    } else if (physical >= 0xFD000 && physical < 0xFD400) {
      video_ram_[physical - 0xFD000] = value;
    } else if (physical >= 0xFD400 && physical < 0xFD800) {
      color_ram_[physical - 0xFD400] = static_cast<std::uint8_t>(value & 0x0F);
    }
    return;
  }
  const std::uint8_t bank = static_cast<std::uint8_t>((physical >> 16) & 0x0F);
  const std::uint16_t offset = static_cast<std::uint16_t>(physical & 0xFFFF);
  if (busen1_ && bank >= 1 && bank <= 4) {
    const std::size_t index = (static_cast<std::size_t>(bank - 1) << 16) + offset;
    if (index < ram_.size()) {
      ram_[index] = value;
    }
    return;
  }
  if ((!busen1_ || bank == 0x0F) && offset < 0x1000) {
    if (offset < 0x0800) {
      buffer_ram_[offset] = value;
    } else {
      extbuf_ram_[offset - 0x0800] = value;
    }
  } else if ((!busen1_ || bank == 0x0F) && offset >= 0xD000 && offset < 0xD800) {
    video_ram_[offset & 0x7FF] = value;
  }
}

// ---- device wiring ----

std::uint8_t Machine::tpi1_pa_r() const {
  std::uint8_t data = 0;
  if (bus_ren_) {
    data |= 0x04;
  }
  if (bus_atn_) {
    data |= 0x08;
  }
  if (bus_dav_) {
    data |= 0x10;
  }
  if (bus_eoi_) {
    data |= 0x20;
  }
  if (bus_ndac_) {
    data |= 0x40;
  }
  if (bus_nrfd_) {
    data |= 0x80;
  }
  return data;
}

std::uint8_t Machine::tpi1_pb_r() const {
  std::uint8_t data = static_cast<std::uint8_t>(tpi1_.driven_pb() & 0x01);  // IFC
  data |= 0x02;       // SRQ: released
  data |= 0x04 | 0x08;  // user port PB2/PB3 pulled up
  data |= 0x80;       // cassette sense: no switch closed
  return data;
}

void Machine::tpi1_pb_w(std::uint8_t data) {
  dramon_ = (data & 0x10) != 0;
  update_memory_view();
}

void Machine::tpi1_ca_w(bool level) {
  if (p500_) {
    statvid_ = level;
  } else {
    graphics_ = level;
  }
}

void Machine::tpi1_cb_w(bool level) {
  if (p500_) {
    vicdotsel_ = level;
  }
}

void Machine::update_memory_view() {
  busen1_ = busy2_ ? dramon_ : false;
}

std::uint8_t Machine::read_keyboard() const {
  std::uint8_t data = 0xFF;
  for (int i = 0; i < 8; ++i) {
    if ((tpi2_pa_ & (1 << i)) == 0) {
      data &= static_cast<std::uint8_t>((~key_columns_[static_cast<std::size_t>(i)] & 0x3F) | 0xC0);
    }
  }
  for (int i = 0; i < 8; ++i) {
    if ((tpi2_pb_ & (1 << i)) == 0) {
      data &= static_cast<std::uint8_t>((~key_columns_[static_cast<std::size_t>(8 + i)] & 0x3F) | 0xC0);
    }
  }
  if ((tpi2_pb_ & 0x01) == 0 && shift_lock_) {
    data &= static_cast<std::uint8_t>(~0x10);
  }
  return data;
}

std::uint8_t Machine::tpi2_pc_r() const {
  if (p500_ || model_.hp) {
    return read_keyboard();
  }
  return static_cast<std::uint8_t>((model_.ntsc ? 0x40 : 0x00) | (read_keyboard() & 0x3F));
}

void Machine::tpi2_pc_w(std::uint8_t data) {
  if (p500_) {
    vicbnksel_ = (data >> 6) & 0x03;
  }
}

// ---- IEEE-488 ----

void Machine::update_ieee() {
  if (!ieee_) {
    return;
  }
  const std::uint8_t pa = tpi1_.driven_pa();
  const bool te = (pa & 0x02) != 0;
  const std::uint8_t host_data = te ? cia_.port_a_driven() : 0xFF;
  IeeeDrive::Lines host;
  host.atn = (pa & 0x08) != 0;
  host.dav = (pa & 0x10) != 0;
  host.eoi = (pa & 0x20) != 0;
  host.ndac = (pa & 0x40) != 0;
  host.nrfd = (pa & 0x80) != 0;
  host.data = host_data;
  ieee_->tick(host);
  const auto& d = ieee_->lines();
  bus_ren_ = (pa & 0x04) != 0;
  bus_atn_ = host.atn && d.atn;
  bus_dav_ = host.dav && d.dav;
  bus_eoi_ = host.eoi && d.eoi;
  bus_ndac_ = host.ndac && d.ndac;
  bus_nrfd_ = host.nrfd && d.nrfd;
  bus_data_ = static_cast<std::uint8_t>(host_data & d.data);
  std::uint8_t fires = 0xFF;
  if ((joystick_[0] & 0x10) != 0) {
    fires &= static_cast<std::uint8_t>(~0x40);
  }
  if ((joystick_[1] & 0x10) != 0) {
    fires &= static_cast<std::uint8_t>(~0x80);
  }
  cia_.set_port_a_input(static_cast<std::uint8_t>(bus_data_ & fires));
    std::uint8_t pb = 0xFF;
    for (int j = 0; j < 2; ++j) {
      for (int b = 0; b < 4; ++b) {
        if ((joystick_[static_cast<std::size_t>(j)] & (1 << b)) != 0) {
          pb &= static_cast<std::uint8_t>(~(1 << (j * 4 + b)));
        }
      }
    }
    cia_.set_port_b_input(pb);
}

void Machine::tod_tick() {
  tpi1_.set_pc_line(0, todclk_);
  if (!todclk_) {
    cia_.tod_pulse();
  }
  todclk_ = !todclk_;
}

// ---- audio ----

void Machine::clock_sid(std::uint64_t to) {
  if (to <= sid_cycles_) {
    return;
  }
  const auto n = static_cast<unsigned>(to - sid_cycles_);
  sid_cycles_ = to;
  const int room = static_cast<int>(sid_audio_.size()) - sid_samples_;
  if (sid_->max_samples(n) <= room) {
    sid_samples_ += sid_->clock(n, sid_audio_.data() + sid_samples_);
  } else {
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

// ---- video ----

std::uint8_t Machine::vic_video_read(std::uint16_t address, bool phi2) {
  const auto ram_at = [this](std::uint32_t offset) -> std::uint8_t {
    return offset < ram_.size() ? ram_[offset] : 0xFF;
  };
  if (phi2) {
    if (statvid_) {
      return video_ram_[address & 0x3FF];
    }
    return ram_at((static_cast<std::uint32_t>(vicbnksel_) << 14) | (address & 0x3FFF));
  }
  if (vicdotsel_) {
    return char_rom_[address & 0x0FFF];
  }
  return ram_at((static_cast<std::uint32_t>(vicbnksel_) << 14) | (address & 0x3FFF));
}

std::uint8_t Machine::vic_read_thunk(void* context, std::uint16_t address, bool phi2) {
  return static_cast<Machine*>(context)->vic_video_read(address, phi2);
}

void Machine::draw_crtc_cell() {
  if (!crtc_) {
    return;
  }
  const int col = crtc_->c0();
  const int row = crtc_->c4();
  const int ra = crtc_->ra();
  if (col == 0) {
    row_ma_ = crtc_->vma();
  }
  if (!crtc_->disptmg() || col >= 80 || row >= 25 || ra > crtc_->reg(9)) {
    return;
  }
  const int row_height = crtc_->reg(9) + 1;
  const int y = static_cast<int>(kCrtcMarginY) + row * row_height + ra;
  if (y < 0 || y >= picture_h_) {
    return;
  }
  const int x = static_cast<int>(kCrtcBorderX) + col * 9;
  if (x < 0 || x + 9 > picture_w_) {
    return;
  }
  const int ma = crtc_->vma();
  const std::uint8_t code = video_ram_[static_cast<std::size_t>(ma) & 0x7FF];
  const int char_addr = (graphics_ ? 0x800 : 0) | ((code & 0x7F) << 4) | (ra & 0x0F);
  const std::uint8_t data = char_rom_[static_cast<std::size_t>(char_addr) & 0x0FFF];
  const bool cursor = crtc_->cudisp();
  const bool invert = (((code >> 7) & 1) != 0) ^ (((row_ma_ >> 13) & 1) != 0) ^ cursor;
  std::uint32_t* out = picture_.data() + static_cast<std::ptrdiff_t>(y) * picture_w_ + x;
  for (int bit = 0; bit < 9; ++bit) {
    const bool dot = bit < 8 ? ((data >> (7 - bit)) & 1) != 0 : false;
    if (dot != invert) {
      out[bit] = ink_;
    }
  }
}

void Machine::render_vic() {
  if (!vic_) {
    return;
  }
  const int skip = blank_lines(*vic_);
  const std::uint8_t* f = vic_->frame();
  for (int y = 0; y < picture_h_; ++y) {
    const std::uint8_t* row =
        f + static_cast<std::ptrdiff_t>(y + skip) * vic_->frame_stride() + vic_window_x_;
    std::uint32_t* out = picture_.data() + static_cast<std::ptrdiff_t>(y) * picture_w_;
    for (int x = 0; x < picture_w_; ++x) {
      out[x] = palette_[row[x] & 0x0F];
    }
  }
}

// ---- tracing ----

std::string Machine::disassemble_text(std::uint16_t address) const {
  auto d = devices::disassemble_m6502(
      address, [this](std::uint16_t a) { return peek_cpu(a); }, devices::M6502Variant::Nmos6502);
  return std::move(d.text);
}

void Machine::trace_instruction(std::uint16_t pc) {
  if (trace_sink_) {
    if (interrupt_entry_) {
      trace_sink_({"====IRQ====", {}});
    }
    char registers[128];
    std::snprintf(registers, sizeof registers, "A:%02X X:%02X Y:%02X S:%02X P:%02X BI:%X BY:%X Cy:%llu",
                  cpu_.A, cpu_.X, cpu_.Y, cpu_.S, cpu_.P, cpu_.bank_i(), cpu_.bank_y(),
                  static_cast<unsigned long long>(cycles_));
    char at[8];
    std::snprintf(at, sizeof at, "$%04X", pc);
    trace_sink_({std::string(at) + "  " + disassemble_text(pc), registers});
  }
  if (exec_hook_) {
    exec_hook_(pc);
  }
  if (step_hook_) {
    step_hook_({pc, 0x100u + cpu_.S, interrupt_entry_});
  }
}

// ---- the cycle ----

void Machine::step_cycle(bool render, bool& frame_done) {
  ++cycles_;

  if (vic_) {
    vic_->tick();
  }

  tod_acc_ += static_cast<std::uint64_t>(2 * tod_hz_);
  if (tod_acc_ >= cpu_hz_) {
    tod_acc_ -= cpu_hz_;
    tod_tick();
  }
  cia_.tick();
  tpi1_.set_pc_line(1, true);
  tpi1_.set_pc_line(2, !cia_.irq());
  tpi1_.set_pc_line(3, true);
  tpi1_.set_pc_line(4, !acia_.irq());

  const bool irq = tpi1_.irq() || (vic_ && vic_->irq());
  cpu_.set_irq(irq);
  if (crtc_) {
    // The memory's refresh holds the CPU by RDY for a cycle: at the first instruction to begin when 20 cycles have gone
    // by since the last (MAME's cbm2.cpp @ 288da95835; Commodore's own Burn-in counts it).
    constexpr std::uint64_t kRefresh = 20;
    const bool refresh = busy2_ && cpu_.sync() && cycles_ >= refreshed_ + kRefresh;
    cpu_.set_rdy(refresh);
    if (refresh) {
      refreshed_ = cycles_ + 1;
    }
  }

  const bool starting = cpu_.sync() && !cpu_.rdy_pin();
  const auto pc = cpu_.address();
  cpu_.decode();
  if (starting) {
    if (cpu_.interrupting()) {
      interrupt_entry_ = true;
    } else {
      if (trace_sink_ || exec_hook_ || step_hook_) {
        trace_instruction(pc);
      }
      interrupt_entry_ = false;
    }
  }
  cpu_.access();
  if (vic_) {
    cpu_.set_rdy(vic_->ba_low());
  }
  update_ieee();
  if (crtc_) {
    if (render) {
      draw_crtc_cell();
    }
    crtc_->clock();
  }
  if (vic_ && vic_->take_frame_done()) {
    frame_done = true;
  }
}

emu::FrameResult Machine::run_frame(emu::RunFlags flags) {
  printed_.clear();
  const bool render = flags.render_video;
  if (render) {
    std::ranges::fill(picture_, kBlack);
  }
  polled_ = false;
  sid_samples_ = 0;
  const std::uint64_t start = cycles_;
  bool frame_done = false;

  if (p500_) {
    for (std::uint64_t i = 0; i < 2 * frame_cycles_ + 1024; ++i) {
      step_cycle(false, frame_done);
      if (frame_done) {
        break;
      }
    }
  } else {
    for (std::uint64_t i = 0; i < frame_cycles_; ++i) {
      step_cycle(render, frame_done);
    }
  }

  clock_sid(cycles_);
  const int samples = sid_samples_;
  audio_.resize(flags.render_audio ? static_cast<std::size_t>(samples) * 2 : 0);
  if (flags.render_audio) {
    for (int i = 0; i < samples; ++i) {
      const std::int16_t s = sid_audio_[static_cast<std::size_t>(i)];
      audio_[static_cast<std::size_t>(2 * i)] = s;
      audio_[static_cast<std::size_t>(2 * i + 1)] = s;
    }
  }
  if (p500_ && render) {
    render_vic();
  }
  return {!polled_, cycles_ - start};
}

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("Machine", 2, [&] {
    ar.sync_vector("Ram", ram_);
    ar.sync_array("BufferRam", std::span(buffer_ram_));
    ar.sync_array("ExtBufRam", std::span(extbuf_ram_));
    ar.sync_array("VideoRam", std::span(video_ram_));
    ar.sync_array("ColorRam", std::span(color_ram_));
    ar.sync_array("Keys", std::span(key_columns_));
    ar.sync("ShiftLock", shift_lock_);
    ar.sync_array("Joystick", std::span(joystick_));
    ar.sync("Dramon", dramon_);
    ar.sync("Busen1", busen1_);
    ar.sync("Busy2", busy2_);
    ar.sync("Graphics", graphics_);
    ar.sync("Statvid", statvid_);
    ar.sync("Vicdotsel", vicdotsel_);
    ar.sync("Vicbnksel", vicbnksel_);
    ar.sync("Tpi2Pa", tpi2_pa_);
    ar.sync("Tpi2Pb", tpi2_pb_);
    ar.sync("Polled", polled_);
    ar.sync("BusRen", bus_ren_);
    ar.sync("BusAtn", bus_atn_);
    ar.sync("BusDav", bus_dav_);
    ar.sync("BusEoi", bus_eoi_);
    ar.sync("BusNdac", bus_ndac_);
    ar.sync("BusNrfd", bus_nrfd_);
    ar.sync("BusData", bus_data_);
    ar.sync("CpuData", cpu_data_);
    ar.sync("Cycles", cycles_);
    ar.sync("TodAcc", tod_acc_);
    ar.sync("TodClk", todclk_);
    ar.sync("SidCycles", sid_cycles_);
    ar.sync("InterruptEntry", interrupt_entry_);
    if (ar.section_version() >= 2) {
      ar.sync("Refreshed", refreshed_);
    } else {
      refreshed_ = cycles_;
    }
    ar.sync("RowMa", row_ma_);
    cpu_.sync_state(ar);
    tpi1_.sync_state(ar);
    tpi2_.sync_state(ar);
    cia_.sync_state(ar);
    acia_.sync_state(ar);
    sid_->sync_state(ar);
    if (crtc_) {
      crtc_->sync_state(ar);
    }
    if (vic_) {
      vic_->sync_state(ar);
    }
  });
  if (ar.is_reading()) {
    sid_samples_ = 0;
  }
}

} // namespace vitrine::cores::cbm2
