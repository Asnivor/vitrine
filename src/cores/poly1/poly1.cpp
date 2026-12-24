// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Polycorp Poly (New Zealand, 1981), made for schools: a 6809 at 1 MHz with BASIC in ROM, colour teletext and
// graphics and no disks, for those are at the other end of its network, in the Proteus (proteus.h). A classroom's Polys
// share one Proteus; here there is one Poly and its server.
//
// The 6809 is in one of two modes, each with its own memory. In system mode, which every interrupt and SWI enters:
//
//   &0000  the user's memory, through the map below
//   &E000  6821: the video port (picture.cpp) and the beeper's gate
//   &E004  6850: a serial port          &E006  its speed
//   &E00C  6821: the keyboard
//   &E014  (development Poly) the drive  &E018  FD1771
//   &E020  6840: the time of day and the beeper
//   &E030  6854: the network, a register every second address
//   &E040  written: to user mode, after one more cycle
//   &E050  the map: sixteen 8K pages, inverted
//   &E060  the map's first half         &E070  its second half
//   &E800  the two teletext pages
//   &F000  the system ROM
//
// In user mode it is all RAM and BASIC, through the map: 48K of RAM with the graphics in it, 16K of ROM, 64K more RAM.
//
// From the Poly-1 Technical Manual (Polycorp, 1982), with MAME's driver (src/mame/skeleton/poly.cpp, BSD-3-Clause,
// Robbbert and Nigel Barnes) and the Poly Preservation Project's listings of the ROMs for what it leaves out. See
// docs/poly1.md.

#include "cores/poly1/poly1.h"

#include "cores/poly1/disks.h"
#include "cores/poly1/keyboard.h"
#include "cores/poly1/picture.h"
#include "cores/poly1/proteus.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/m6809_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6809/m6809.h"
#include "devices/io/mc6821/mc6821.h"
#include "devices/io/mc6840/mc6840.h"
#include "devices/io/mc6850/mc6850.h"
#include "devices/io/mc6854/mc6854.h"
#include "devices/sound/beeper/one_bit_beeper.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using poly1::Picture;
using poly1::Proteus;
using poly1::Rom;

constexpr int kClockHz = 1'004'800; // 12.0576 MHz / 12
constexpr int kFrameCycles = Picture::kLineCycles * Picture::kLines;

constexpr std::uint16_t kSystemPorts = 0xE000;
constexpr std::uint16_t kTextBase = 0xE800;
constexpr std::uint16_t kSystemRom = 0xF000;
constexpr std::size_t kTextSize = 0x800;
constexpr std::size_t kUserSize = 0x20000;
constexpr std::size_t kBasicBase = 0xC000;
constexpr std::size_t kBasicRoms = 4;
constexpr std::size_t kGraphics = 0x4000;
constexpr std::size_t kSecondGraphics = 0x8000;
constexpr std::size_t kGraphicsSize = 0x2000;

struct RomFile {
  const char* id;
  const char* label;
  const char* sha1;
};
struct Model {
  const char* id;
  const char* label;
  const char* description;
  RomFile system;
  std::array<RomFile, kBasicRoms> basic;
  bool second;      // a Poly 2
  bool stand_alone; // with its own drives, and no network
};
constexpr std::array<Model, 5> kModels = {{
    {"poly1-34",
     "Poly-1 (BASIC 3.4)",
     "Goes with the version 2 disks, dated 1983.",
     {"poly1.system34", "system ROM of BASIC 3.4 (bios.u86)", "103dce01a86a47e7e235c9d2f820fa1501ab9800"},
     {{{"poly1.basic34_1", "BASIC 3.4, 1 of 4 (bas1.u92)", "8d2d0980afb8c447cf235325e4dc15ed2a200f16"},
       {"poly1.basic34_2", "BASIC 3.4, 2 of 4 (bas2.u91)", "0b37f2dfa241fac1bf06ca93b19e44a660c7758e"},
       {"poly1.basic34_3", "BASIC 3.4, 3 of 4 (bas3.u90)", "d22edea312567596b4ef92290ffe52a25de01487"},
       {"poly1.basic34_4", "BASIC 3.4, 4 of 4 (bas4.u89)", "4e41ea2ec127b9ed277f5a62d52cb3432d64aa84"}}},
     false,
     false},
    {"poly1",
     "Poly-1 (BASIC 2.3)",
     "With older ROMs. Few of the system disks start on it.",
     {"poly1.system23", "system ROM of BASIC 2.3 (plrt16v3e9.u86)", "b642c281e54ad9698cfaec19508ae8b4df50c296"},
     {{{"poly1.basic23_1", "BASIC 2.3, 1 of 4 (v3bas1.u92)", "af1a73434c9f5524c5a1a5e19d06500ad1b643d1"},
       {"poly1.basic23_2", "BASIC 2.3, 2 of 4 (v3bas2.u91)", "54e71e34b55a5ee41a9e0da05d9c9cbcb2fb80c2"},
       {"poly1.basic23_3", "BASIC 2.3, 3 of 4 (v3bas3.u90)", "214aab19e096ddfd417993d48c11f81ec139fef3"},
       {"poly1.basic23_4", "BASIC 2.3, 4 of 4 (v3bas4.u89)", "41482517a5dfc64f3728732b3907cee636674de4"}}},
     false,
     false},
    {"poly2",
     "Poly-2 (BASIC 3.1)",
     "The second machine, with another keyboard.",
     {"poly1.system31", "system ROM of BASIC 3.1 (sys31.u86)", "934f84a7a99a76b0a017379a6ecd8a8e444cd085"},
     {{{"poly1.basic31_1", "BASIC 3.1, 1 of 4 (bas1.u92)", "330d31b5c90c82c08c62e2df40669ca62c8fffed"},
       {"poly1.basic31_2", "BASIC 3.1, 2 of 4 (bas2.u91)", "7da2663f253031a587705b9db9a18e93ba4db2cf"},
       {"poly1.basic31_3", "BASIC 3.0 and 3.1, 3 of 4 (bas3.u90)", "7912a9da29d682bb5922f3adf6136b4efc0494dc"},
       {"poly1.basic31_4", "BASIC 3.1, 4 of 4 (bas4.u89)", "d413490d043845ce4a9cf5cc70bd92ddc931c837"}}},
     true,
     false},
    {"poly2-30",
     "Poly-2 (BASIC 3.0)",
     "Goes with version 3.0 disks.",
     {"poly1.system30", "system ROM of BASIC 3.0 (plrt17-5-11-84.u86)", "005584310f1c689a9b1bb549989c5fedabead6c4"},
     {{{"poly1.basic30_1", "BASIC 3.0, 1 of 4 (bas1-12-12-84.u92)", "e801db28419eedf6eebdbb5a7eb551ba36c43cd6"},
       {"poly1.basic30_2", "BASIC 3.0, 2 of 4 (bas2-12-12-84.u91)", "71c47a0d3dba096a6a79300edf56ffedce276ac6"},
       {"poly1.basic31_3", "BASIC 3.0 and 3.1, 3 of 4 (bas3.u90)", "7912a9da29d682bb5922f3adf6136b4efc0494dc"},
       {"poly1.basic30_4", "BASIC 3.0, 4 of 4 (bas4-12-12-84.u89)", "3ec5cc49a426fc921bbadb2bcc1b86b4768627fa"}}},
     true,
     false},
    {"polydev",
     "Poly-1 development system",
     "Polycorp's own: with two 5.25-inch drives in place of the network.",
     {"poly1.systemdev", "system ROM of the development Poly (slrt15_00f9.bin)",
      "c5c74b0f66e8969c12db03899244e18228be38eb"},
     {{{"poly1.basic34_1", "BASIC 3.4, 1 of 4 (bas1.u92)", "8d2d0980afb8c447cf235325e4dc15ed2a200f16"},
       {"poly1.basic34_2", "BASIC 3.4, 2 of 4 (bas2.u91)", "0b37f2dfa241fac1bf06ca93b19e44a660c7758e"},
       {"poly1.basic34_3", "BASIC 3.4, 3 of 4 (bas3.u90)", "d22edea312567596b4ef92290ffe52a25de01487"},
       {"poly1.basic34_4", "BASIC 3.4, 4 of 4 (bas4.u89)", "4e41ea2ec127b9ed277f5a62d52cb3432d64aa84"}}},
     false,
     true},
}};
constexpr const char* kServerFirmware = "poly1.proteus";

const Model& model_of(std::string_view id) {
  for (const Model& model : kModels) {
    if (model.id == id) {
      return model;
    }
  }
  throw std::runtime_error("Poly: no such model: " + std::string(id));
}

template <std::size_t Count>
constexpr unsigned pick_bits(unsigned value, const std::array<int, Count>& order) {
  unsigned out = 0;
  for (const int bit : order) {
    out = out << 1 | (value >> bit & 1);
  }
  return out;
}

// The boards cross the lines of their ROM sockets, so a ROM read in a programmer is out of order. The order is MAME's.
Rom as_the_cpu_sees(std::span<const std::uint8_t> rom) {
  constexpr std::array<int, 8> kData = {3, 4, 2, 5, 1, 6, 0, 7};
  constexpr std::array<int, 12> kAddress = {10, 8, 4, 2, 0, 1, 3, 5, 6, 7, 9, 11};
  Rom out{};
  for (unsigned at = 0; at < out.size(); ++at) {
    out[at] = static_cast<std::uint8_t>(pick_bits(rom[pick_bits(at, kAddress)], kData));
  }
  return out;
}

Rom firmware_rom(const CoreCreateParams& params, const char* id) {
  const auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != poly1::kRomSize) {
    throw std::runtime_error(std::string("The Poly needs its firmware (") + id + "): see the firmware manager.");
  }
  return as_the_cpu_sees(*data);
}

// The Proteus's is found either way: its reset vector points into the ROM. A Proteus and its system disks bear a serial
// number, and a disk of another's doesn't start; a zero in the ROM takes any.
Rom server_rom(const CoreCreateParams& params) {
  constexpr std::size_t kSerialNumber = 2;
  const auto data = params.firmware ? params.firmware(kServerFirmware) : std::nullopt;
  if (!data || data->size() != poly1::kRomSize) {
    throw std::runtime_error("The Poly needs its server's firmware (poly1.proteus): see the firmware manager.");
  }
  Rom rom{};
  std::ranges::copy(*data, rom.begin());
  if ((rom[poly1::kRomSize - 2] & 0xF0) != 0xF0) {
    rom = as_the_cpu_sees(*data);
  }
  if (params.sync_settings.get_string("serial_number") == "any") {
    rom[kSerialNumber] = 0;
    rom[kSerialNumber + 1] = 0;
  }
  return rom;
}

class Poly;

struct Link {
  Poly* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
};
using Cpu = devices::M6809<Link>;

class Poly final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Poly(const CoreCreateParams& params)
      : MachineBase("Polycorp Poly", kClockHz, kFrameCycles),
        model_(model_of(params.sync_settings.get_string("model"))), link_{this}, cpu_(link_),
        keyboard_(controller_, model_.second),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    system_rom_ = firmware_rom(params, model_.system.id);
    for (std::size_t index = 0; index < kBasicRoms; ++index) {
      const Rom rom = firmware_rom(params, model_.basic[index].id);
      std::ranges::copy(rom, user_.begin() + static_cast<std::ptrdiff_t>(kBasicBase + index * poly1::kRomSize));
    }
    timer_.chain_first_to_second(true);
    add_power_buttons();

    add_domain(user_domain_);
    add_domain(bus_);
    add_domain(text_domain_);
    add_domain(system_domain_);
    if (model_.stand_alone) {
      drives_ = std::make_unique<FluxStation>(poly1::disk_setup(kClockHz, false));
    } else {
      server_ = std::make_unique<Proteus>(server_rom(params), network_);
      server_domain_ = std::make_unique<ByteSpanDomain>("Proteus RAM", server_->ram());
      add_domain(*server_domain_);
      offer<Printer>(server_->printer());
    }
    disks().attach(bay_);
    offer<MediaBay>(bay_);
    offer<DriveActivity>(disks());
    offer<DiskInfo>(disks());
    offer<DriveLight>(disks());
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input, keyboard_port_);
    if (server_ != nullptr) {
      server_->begin_frame();
    } else {
      drives_->catch_up(clock_);
    }
    picture_.start_field();
    line_ = 0;
    while (frame_cycle_ < kFrameCycles) {
      if (reset_held_) {
        for (int cycle = 0; cycle < Picture::kLineCycles; ++cycle) {
          tick();
        }
      } else {
        cpu_.step();
      }
      if (server_ != nullptr) {
        server_->run_until(server_time());
      }
    }
    draw_until(Picture::kLines);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualWidth = 768;
    return {picture_.pixels(), Picture::kWidth, Picture::kHeight, Picture::kWidth, kVirtualWidth, Picture::kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("poly1", 1, [&] {
      archive.sync_array("low_ram", std::span(user_).first(kBasicBase));
      archive.sync_array("high_ram", std::span(user_).subspan(kUserSize / 2));
      archive.sync_array("text", std::span(text_));
      archive.sync_array("map", std::span(map_));
      archive.sync("second_map", second_map_);
      archive.sync("user_mode", user_mode_);
      archive.sync("leaving", leaving_);
      archive.sync("drive", drive_);
      cpu_.sync_state(archive);
      video_port_.sync_state(archive);
      keyboard_port_.sync_state(archive);
      serial_.sync_state(archive);
      timer_.sync_state(archive);
      network_.sync_state(archive);
      keyboard_.sync_state(archive);
      beeper_.sync_state(archive);
      picture_.sync_state(archive);
      if (server_ != nullptr) {
        server_->sync_state(archive);
      } else {
        drives_->sync_state(archive);
      }
    });
  }

private:
  [[nodiscard]] FluxStation& disks() { return server_ != nullptr ? server_->disks() : *drives_; }
  // The Proteus has a crystal of its own.
  [[nodiscard]] std::int64_t server_time() const { return clock_ * Proteus::kClockHz / kClockHz; }

  // ---- power and reset ----
  void power_on() override {
    std::fill_n(user_.begin(), kBasicBase, std::uint8_t{0});
    std::fill(user_.begin() + static_cast<std::ptrdiff_t>(kUserSize / 2), user_.end(), std::uint8_t{0});
    text_.fill(0);
    map_.fill(0);
    serial_.power_on();
    if (server_ != nullptr) {
      server_->power_on();
    } else {
      poly1::start_disks(*drives_, false);
    }
    cpu_.power_on();
    reset_line();
  }
  void reset_line() override {
    video_port_.reset();
    keyboard_port_.reset();
    keyboard_.release(keyboard_port_);
    timer_.reset();
    network_.reset();
    user_mode_ = false;
    leaving_ = 0;
    second_map_ = false;
    video_port_changed();
    cpu_.reset();
  }

  // ---- memory ----
  [[nodiscard]] std::size_t mapped(std::uint16_t address) const {
    const std::size_t entry = static_cast<std::size_t>(address >> 13) + (second_map_ ? 8 : 0);
    return static_cast<std::size_t>(~map_[entry] & 0x0F) << 13 | (address & 0x1FFF);
  }
  [[nodiscard]] static bool is_basic(std::size_t place) { return place >= kBasicBase && place < kUserSize / 2; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (user_mode_ || address < kSystemPorts) {
      return user_[mapped(address)];
    }
    if (address >= kSystemRom) {
      return system_rom_[address - kSystemRom];
    }
    if (address >= kTextBase) {
      return text_[address - kTextBase];
    }
    switch (address & 0x7FC) {
    case 0x000:
      return video_port_.read(address & 3);
    case 0x004:
      return address < kSystemPorts + 6 ? serial_.peek(address & 1) : 0;
    case 0x00C:
      return keyboard_port_.read(address & 3);
    case 0x020:
    case 0x024:
      return timer_.peek(address & 7);
    case 0x030:
    case 0x034:
      return network_.peek((address & 7) / 2);
    case 0x050:
    case 0x054:
    case 0x058:
    case 0x05C:
      return map_[address & 0x0F];
    default:
      return 0;
    }
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (user_mode_ || address < kSystemPorts) {
      const std::size_t place = mapped(address);
      if (!is_basic(place)) {
        user_[place] = value;
      }
    } else if (address >= kTextBase && address < kSystemRom) {
      text_[address - kTextBase] = value;
    }
  }

  [[nodiscard]] std::uint8_t read_bus(std::uint16_t address) {
    tick();
    if (user_mode_ || address < kSystemPorts || address >= kTextBase) {
      return peek(address);
    }
    switch (address & 0x7FC) {
    case 0x000:
      return video_port_.read_access(address & 3);
    case 0x004:
      return address < kSystemPorts + 6 ? serial_.read(address & 1) : 0;
    case 0x00C:
      polled_ = polled_ || (address & 3) == 2;
      return keyboard_port_.read_access(address & 3);
    case 0x018:
      if (drives_ != nullptr) {
        drives_->catch_up(clock_);
        return drives_->controller().read(address & 3);
      }
      return 0;
    case 0x020:
    case 0x024:
      return timer_.read(address & 7);
    case 0x030:
    case 0x034:
      return network_.read((address & 7) / 2);
    default:
      return peek(address);
    }
  }
  void write_bus(std::uint16_t address, std::uint8_t value) {
    tick();
    if (user_mode_ || address < kSystemPorts || address >= kTextBase) {
      poke(address, value);
      return;
    }
    debug_.port_write(address, value);
    switch (address & 0x7FC) {
    case 0x000:
      video_port_.write(address & 3, value);
      video_port_changed();
      break;
    case 0x004:
      if (address < kSystemPorts + 6) {
        serial_.write(address & 1, value);
      }
      break;
    case 0x00C:
      keyboard_port_.write(address & 3, value);
      break;
    case 0x014:
      select_drive(value);
      break;
    case 0x018:
      if (drives_ != nullptr) {
        drives_->catch_up(clock_);
        drives_->controller().write(address & 3, value);
      }
      break;
    case 0x020:
    case 0x024:
      timer_.write(address & 7, value);
      break;
    case 0x030:
    case 0x034:
      network_.write((address & 7) / 2, value);
      break;
    case 0x040:
      leaving_ = 2;
      break;
    case 0x050:
    case 0x054:
    case 0x058:
    case 0x05C:
      map_[address & 0x0F] = static_cast<std::uint8_t>(value & 0x0F);
      break;
    case 0x060:
      second_map_ = false;
      break;
    case 0x070:
      second_map_ = true;
      break;
    default:
      break;
    }
  }

  void select_drive(std::uint8_t value) {
    constexpr int kDriveBits = 0x03;
    constexpr int kSideBit = 0x40;
    drive_ = value;
    if (drives_ != nullptr) {
      drives_->catch_up(clock_);
      const int drive = value & kDriveBits;
      drives_->controller().select(drive < FluxStation::kDrives ? drive : -1, (value & kSideBit) != 0 ? 1 : 0, false);
    }
  }
  void video_port_changed() {
    constexpr int kBeeperOff = 0x80;
    constexpr int kBeeper = 2;
    const bool off = (video_port_.a_output() & kBeeperOff) != 0;
    timer_.set_gate(kBeeper, off);
    video_port_.set_ca1(off);
  }

  // A cycle passes.
  void tick() {
    advance_clock(1);
    if (leaving_ > 0 && --leaving_ == 0) {
      user_mode_ = true;
    }
    timer_.advance(1);
    const bool level = timer_.output(2);
    if (level != beeper_.level()) {
      beeper_.set_level(synth_, sound_time(), level);
    }
    if (serial_.transmit_ready()) {
      (void)serial_.transmit(); // nothing is connected
    }
    cpu_.irq = timer_.interrupt() || network_.interrupt() || keyboard_port_.irq_a() || keyboard_port_.irq_b() ||
               video_port_.irq_a() || video_port_.irq_b() || serial_.irq();
    draw_until(frame_cycle_ / Picture::kLineCycles);
  }

  void draw_until(int line) {
    for (line = std::min(line, Picture::kLines); line_ < line; ++line_) {
      const std::span<const std::uint8_t> memory(user_);
      picture_.draw_line(line_, {text_, memory.subspan(kGraphics, kGraphicsSize),
                                 memory.subspan(kSecondGraphics, kGraphicsSize), video_port_.a_output(),
                                 video_port_.b_output()});
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"poly1"}; }

  const Model& model_;
  Link link_;
  Cpu cpu_;
  devices::Mc6821 video_port_;
  devices::Mc6821 keyboard_port_;
  devices::Mc6850 serial_;
  devices::Mc6840 timer_;
  devices::Mc6854 network_;
  poly1::Keyboard keyboard_;
  devices::OneBitBeeper beeper_{"beeper"};
  Picture picture_;
  std::unique_ptr<Proteus> server_; // or
  std::unique_ptr<FluxStation> drives_;
  SlotBay bay_;

  std::array<std::uint8_t, kUserSize> user_{}; // BASIC's ROMs in their place among the RAM
  std::array<std::uint8_t, kTextSize> text_{};
  std::array<std::uint8_t, 16> map_{};
  Rom system_rom_{};
  bool second_map_ = false;
  bool user_mode_ = false;
  int leaving_ = 0; // cycles until user mode
  std::uint8_t drive_ = 0;
  int line_ = 0; // the next to draw

  M6809Debug<Cpu> debug_;
  bool interrupt_entered_ = false;
  BusDomain bus_;
  ByteSpanDomain user_domain_{"User Memory", std::span(user_)};
  ByteSpanDomain text_domain_{"Teletext", std::span(text_)};
  ByteSpanDomain system_domain_{"System ROM", std::span(system_rom_), false};
  std::unique_ptr<ByteSpanDomain> server_domain_;
};

std::uint8_t Link::read(std::uint16_t address) {
  if (machine_->cpu_.data_cycle()) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read_bus(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write_bus(address, value);
}
void Link::instruction_start(std::uint16_t pc) {
  machine_->debug_.instruction(pc, std::exchange(machine_->interrupt_entered_, false));
}
void Link::interrupt_taken(std::uint16_t /*vector*/) {
  machine_->interrupt_entered_ = true;
  machine_->user_mode_ = false;
  machine_->leaving_ = 0;
}

class PolyFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"poly1",
                                "",
                                "Polycorp Poly",
                                "Polycorp Poly",
                                "Vitrine contributors",
                                "New Zealand's school computers, the Poly-1 and Poly-2, with their network's disk "
                                "server, the Proteus.",
                                "Polycorp",
                                1981};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr const char* kVideo = "two SAA5050 teletext pages, two graphics pages of 240x204, 8 colours";
    static constexpr const char* kServer = "network to a Proteus server: 6809, two 8-inch disk drives";
    static constexpr emu::ModelParts kParts[] = {
        {"poly1", "Motorola 6809, 1 MHz", kVideo, "beeper", "112K", kServer},
        {"poly1-34", "Motorola 6809, 1 MHz", kVideo, "beeper", "112K", kServer},
        {"poly2", "Motorola 6809, 1 MHz", kVideo, "beeper", "112K", kServer},
        {"poly2-30", "Motorola 6809, 1 MHz", kVideo, "beeper", "112K", kServer},
        {"polydev", "Motorola 6809, 1 MHz", kVideo, "beeper", "112K", "FD1771, two 5.25-inch disk drives"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> options;
      for (const Model& model : kModels) {
        options.push_back({model.id, model.label});
      }
      schema.add_enum("model", "Model", "A system disk must be of the version of the ROMs.", kModels.front().id,
                      std::move(options));
      schema.add_enum("serial_number", "System disks",
                      "Each Proteus took only the system disks made for it, by a serial number in its ROM.", "any",
                      {{"any", "Of any Proteus"}, {"own", "Of this ROM's Proteus only"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Beeper volume", "The machine's one sound.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&](const RomFile& file, bool required) {
        const auto same = [&](const FirmwareRequirement& other) { return other.id == file.id; };
        if (std::ranges::none_of(list, same)) {
          const std::string label = std::string("Poly ") + file.label;
          list.push_back({file.id, label, required, {{file.sha1, poly1::kRomSize, label}}});
        }
      };
      for (const Model& model : kModels) {
        const bool required = &model == &kModels.front();
        add(model.system, required);
        for (const RomFile& file : model.basic) {
          add(file, required);
        }
      }
      const char* label = "Proteus ROM, version 3.0 (proteusv30)";
      list.push_back(
          {kServerFirmware,
           label,
           true,
           {{"b00a4c13cb3bb5b1a7b5eabdc0cb0415de001d4d", poly1::kRomSize, label},
            {"f73aff8b3d85448f603a2fe807e3a7e02550db27", poly1::kRomSize, "the same, as read from the chip"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(poly1::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Poly>(params); }
};

} // namespace

const emu::CoreFactory& poly1_factory() {
  static const PolyFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
