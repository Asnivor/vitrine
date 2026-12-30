// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/ussr/radio86.cpp, radio86.h, radio86_m.cpp (Miodrag Milanovic; the Radio-86RK
//   memory map, reset shadow and PPI wiring), mikrosha.cpp and apogee.cpp (the Mikrosha and Apogey BK-01
//   maps, PPI/PIT wiring and character generators), and src/lib/formats/rk_cas.cpp (the cassette formats);
//   BSD-3-Clause, see licenses/MAME-radio86-BSD-3-Clause.txt.
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.

// The Radio-86RK family (docs/radio86rk.md). An Intel 8080 at 16 MHz / 9 (1.777 MHz) with an 8255 PPI for
// the keyboard and the cassette, an 8275 CRT controller (16 MHz / 12 character clock, 6 pixels a
// character, 50 Hz) fed through an 8257 DMA controller's channel 2 (16 MHz / 9, the CPU held while it
// runs), a character generator and, on the Apogey BK-01, an 8253 timer driving the speaker. The monitor
// boots from a ROM overlaid on the bottom of RAM until the first access to the top of memory. See the
// models in sync_schema().

#include "cores/radio86rk/radio86rk.h"

#include "common/hash.h"
#include "cores/radio86rk/keyboard.h"
#include "cores/radio86rk/partner.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/cpu/i8080/i8080_disassembler.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8257/i8257.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/i8275/i8275.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using radio86rk::Keyboard;

constexpr int kMasterHz = 16'000'000;
constexpr int kCpuTicks = 9;       // the 8080's clock: 16 MHz / 9
constexpr int kCharTicks = 12;     // the 8275's character clock: 16 MHz / 12
constexpr int kFrameMasterTicks = 319'920; // 86 characters x 12 ticks x 310 lines (50.0125 Hz)
constexpr int kTapeHz = 3'500'000;
constexpr int kFramebufferWidth = 468; // the 8275's active display: 78 characters x 6 pixels
constexpr int kFramebufferHeight = 300; // 30 character rows x 10 scanlines
constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kWhite = 0xFFA0A0A0u;
constexpr std::uint32_t kHighlight = 0xFFFFFFFFu;
constexpr std::size_t kRomCapacity = 4096;
constexpr std::size_t kChargenCapacity = 2048;
constexpr std::size_t kRamCapacity = 0x10000;

enum class Model { Radio86, Radio16, Mikrosha, Apogey };

Model model_from_setting(std::string_view value) {
  if (value == "Radio-86RK 16K") {
    return Model::Radio16;
  }
  if (value == "Mikrosha") {
    return Model::Mikrosha;
  }
  if (value == "Apogey BK-01") {
    return Model::Apogey;
  }
  return Model::Radio86;
}

std::string lowercase(std::string text) {
  for (char& c : text) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return text;
}

std::string extension_of(const std::string& name) {
  const auto dot = name.rfind('.');
  if (dot == std::string::npos) {
    return {};
  }
  return lowercase(name.substr(dot + 1));
}

std::uint8_t hex_digit(unsigned value) {
  return static_cast<std::uint8_t>(value < 10 ? '0' + value : 'A' + value - 10);
}

std::string hex_bytes(const std::uint8_t* bytes, std::size_t count, int width) {
  std::string out;
  out.reserve(count * static_cast<std::size_t>(width + 1));
  for (std::size_t i = 0; i < count; ++i) {
    if (i != 0) {
      out += ' ';
    }
    const std::uint8_t value = bytes[i];
    for (int shift = (width - 1) * 4; shift >= 0; shift -= 4) {
      out += static_cast<char>(hex_digit((value >> shift) & 0xF));
    }
  }
  return out;
}

std::string hex_value(unsigned value, int digits) {
  std::string out(static_cast<std::size_t>(digits), '0');
  for (int i = 0; i < digits; ++i) {
    const int shift = (digits - 1 - i) * 4;
    out[static_cast<std::size_t>(i)] = static_cast<char>(hex_digit((value >> shift) & 0xF));
  }
  return out;
}

class Radio86Rk;

struct CpuLink {
  Radio86Rk* machine_ = nullptr;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};

struct Radio86TapeHost : devices::TapeHost {
  explicit Radio86TapeHost(Radio86Rk* machine) : machine_(machine) {}
  Radio86Rk* machine_ = nullptr;
  [[nodiscard]] std::int64_t total_cycles() const override;
};

struct MainPpiPorts {
  Radio86Rk* machine_ = nullptr;
  void ppi_port_a_output(int value);
  int ppi_port_a_input();
  int ppi_port_b_input();
  void ppi_port_b_output(int value);
  void ppi_port_c_output(int latch, bool lower_out, bool upper_out);
  int ppi_port_c_pins();
};

struct AuxPpiPorts {
  Radio86Rk* machine_ = nullptr;
  void ppi_port_a_output(int) {}
  int ppi_port_a_input() { return 0xFF; }
  int ppi_port_b_input() { return 0xFF; }
  void ppi_port_b_output(int value);
  void ppi_port_c_output(int, bool, bool) {}
  int ppi_port_c_pins() { return 0xFF; }
};

struct BusDomain : MemoryDomain {
  Radio86Rk* machine_ = nullptr;
  [[nodiscard]] std::string_view name() const override;
  [[nodiscard]] std::uint64_t size() const override { return 65536; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override;
  void poke(std::uint64_t address, std::uint8_t value) override;
};

class Radio86Rk final : public Core,
                        private MemoryDomains,
                        private MediaBay,
                        private OnScreenKeyboard,
                        private DriveLight,
                        private TapeDeckStatus,
                        private Debuggable,
                        private Disassembler,
                        private Tracer,
                        private ExecHooks,
                        private devices::I8275Host,
                        private devices::I8257Host {
  friend struct CpuLink;
  friend struct Radio86TapeHost;
  friend struct MainPpiPorts;
  friend struct AuxPpiPorts;
  friend struct BusDomain;

public:
  using Cpu = devices::I8080<CpuLink>;

  explicit Radio86Rk(const CoreCreateParams& params)
      : model_(model_from_setting(params.sync_settings.get_string("model"))),
        model_name_(params.sync_settings.get_string("model")),
        controller_(model_name_ == "Mikrosha" ? "Mikrosha" : model_name_),
        keyboard_(controller_, model_ == Model::Mikrosha ? Keyboard::Layout::Mikrosha : Keyboard::Layout::Radio86),
        cpu_link_{this},
        cpu_(cpu_link_),
        tape_host_{this},
        deck_(tape_host_, static_cast<double>(kMasterHz) / (static_cast<double>(kCpuTicks) * kTapeHz)),
        ppi1_ports_{this},
        ppi2_ports_{this},
        ppi1_(ppi1_ports_),
        ppi2_(ppi2_ports_),
        pit_(),
        dma_(*this),
        crtc_(*this, 6),
        synth_(),
        accelerate_(params.sync_settings.get_bool("accelerate")) {
    const auto load = [&](const std::string& id, std::size_t size) {
      const auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != size) {
        throw std::runtime_error("The " + model_name_ + " needs its firmware (" + id +
                                 "): see the firmware manager.");
      }
      return *data;
    };

    switch (model_) {
    case Model::Radio86:
    case Model::Radio16: {
      ram_size_ = model_ == Model::Radio16 ? 0x4000 : 0x8000;
      const std::string monitor_id = model_ == Model::Radio16 ? "radio86rk.bios16" : "radio86rk.bios";
      const auto monitor = load(monitor_id, 2048);
      std::copy(monitor.begin(), monitor.end(), rom_.begin());
      std::copy(monitor.begin(), monitor.end(), rom_.begin() + 2048);
      rom_size_ = kRomCapacity;
      const auto font = load("radio86rk.chargen", 1024);
      std::copy(font.begin(), font.end(), chargen_.begin());
      chargen_size_ = 1024;
      break;
    }
    case Model::Mikrosha: {
      ram_size_ = 0x8000;
      const auto monitor = load("mikrosha.bios", 2048);
      std::fill(rom_.begin(), rom_.end(), static_cast<std::uint8_t>(0xFF));
      std::copy(monitor.begin(), monitor.end(), rom_.begin());
      rom_size_ = 2048;
      const auto font = load("mikrosha.chargen", 2048);
      std::copy(font.begin(), font.end(), chargen_.begin());
      chargen_size_ = 2048;
      break;
    }
    case Model::Apogey: {
      ram_size_ = 0xEC00;
      const auto monitor = load("apogee.bios", kRomCapacity);
      std::copy(monitor.begin(), monitor.end(), rom_.begin());
      rom_size_ = kRomCapacity;
      const auto font = load("apogee.chargen", 2048);
      std::copy(font.begin(), font.end(), chargen_.begin());
      chargen_size_ = 2048;
      break;
    }
    }
    ram_domain_.rebind(std::span(ram_.data(), ram_size_));
    rom_domain_.rebind(std::span(rom_.data(), rom_size_));
    chargen_domain_.rebind(std::span(chargen_.data(), chargen_size_));
    bus_domain_.machine_ = this;
    domains_ = {&ram_domain_, &bus_domain_, &rom_domain_, &chargen_domain_};

    tape_buttons_.push_back(controller_.add_button("Play Tape", "Tape"));
    tape_buttons_.push_back(controller_.add_button("Stop Tape", "Tape"));
    tape_buttons_.push_back(controller_.add_button("Rewind Tape", "Tape"));
    tape_buttons_.push_back(controller_.add_button("Next Tape Block", "Tape"));
    tape_buttons_.push_back(controller_.add_button("Prev Tape Block", "Tape"));
    tape_buttons_.push_back(controller_.add_button("Record Tape", "Tape"));
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");

    slots_.push_back({"tape",
                      "Tape",
                      {"rk", "rkr", "rka", "rku", "rks", "rko", "rkp", "rkm", "rk8", "gam", "g16", "pki", "wav",
                       "csw"},
                      true});
    dma_.set_reverse_rw_mode(true);
    synth_.set_rates(static_cast<double>(kMasterHz), static_cast<double>(kAudioSampleRate));
    reset(true);
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(power_button_);
    const bool restart = input.pressed(reset_button_);
    if (power && !power_held_) {
      reset(true);
    } else if (restart && !reset_held_) {
      reset(false);
    }
    power_held_ = power;
    reset_held_ = restart;

    keyboard_.sample(input);
    for (std::size_t index = 0; index < tape_buttons_.size(); ++index) {
      const bool down = input.pressed(tape_buttons_[index]);
      if (down && !tape_held_[index]) {
        tape_button(static_cast<int>(index));
      }
      tape_held_[index] = down;
    }
    polled_ = false;

    const std::int64_t frame_time_start = master_time_;
    const std::int64_t frame_end = frame_start_master_ + kFrameMasterTicks;
    while (master_time_ < frame_end) {
      sync_crtc();
      if (dma_.active()) {
        dma_.clock();
        advance_cpu_cycles(1);
        continue;
      }
      if (reset_held_) {
        advance_cpu_cycles(1);
        continue;
      }
      const std::uint32_t spent = cpu_.step();
      if (spent == 0) {
        advance_cpu_cycles(1);
      } else {
        advance_cpu_cycles(static_cast<int>(spent));
      }
    }
    sync_crtc();
    const std::int64_t elapsed_master = master_time_ - audio_base_master_;
    audio_ = synth_.end_frame(static_cast<std::uint32_t>(std::max<std::int64_t>(1, elapsed_master)));
    audio_base_master_ = master_time_;
    if (!flags.render_audio) {
      audio_ = {};
    }
    frame_start_master_ += kFrameMasterTicks;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>((master_time_ - frame_time_start) / kCpuTicks)};
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kFramebufferWidth, kFramebufferHeight, kFramebufferWidth, kFramebufferWidth,
            kFramebufferWidth * 3 / 4, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kMasterHz), static_cast<std::uint64_t>(kFrameMasterTicks)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}

  void sync_state(StateArchive& archive) override {
    archive.section("radio86rk", 1, [&] {
      archive.sync_array("ram", std::span(ram_.data(), ram_size_));
      archive.sync_array("rom", std::span(rom_.data(), rom_size_));
      archive.sync_array("chargen", std::span(chargen_.data(), chargen_size_));
      archive.sync_array("framebuffer", std::span(framebuffer_));
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("shadow", shadow_);
      archive.sync("keyboard_mask", keyboard_mask_);
      archive.sync("font_page", font_page_);
      archive.sync("tape_out", tape_out_);
      archive.sync("polled", polled_);
      archive.sync("power_held", power_held_);
      archive.sync("reset_held", reset_held_);
      archive.sync("master_time", master_time_);
      archive.sync("frame_start_master", frame_start_master_);
      archive.sync("audio_base_master", audio_base_master_);
      archive.sync("speaker_level", speaker_level_);
      archive.sync("pit_clock_accum", pit_clock_accum_);
      archive.sync("crtc_irq_line", crtc_irq_line_);
      archive.sync_array("tape_held", std::span(tape_held_));
      cpu_.sync_state(archive);
      dma_.sync_state(archive);
      crtc_.sync_state(archive);
      ppi1_.sync_state(archive);
      ppi2_.sync_state(archive);
      pit_.sync_state(archive);
      synth_.sync_state(archive);
      const auto previous = tapes_.current();
      tapes_.sync_state(archive, "radio86rk/tape");
      if (archive.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(archive);
    });
  }

private:
  // ---- the machine's reset, memory and I/O ----
  void reset(bool power) {
    if (power) {
      ram_.fill(0);
    }
    std::fill(framebuffer_.begin(), framebuffer_.end(), kBlack);
    shadow_ = true;
    keyboard_mask_ = 0;
    font_page_ = 0;
    tape_out_ = false;
    polled_ = false;
    power_held_ = false;
    reset_held_ = false;
    tape_held_.fill(0);
    master_time_ = 0;
    frame_start_master_ = 0;
    audio_base_master_ = 0;
    speaker_level_ = 0;
    pit_clock_accum_ = 0;
    crtc_irq_line_ = false;
    cpu_.reset();
    dma_.reset();
    crtc_.reset();
    ppi1_.reset();
    ppi2_.reset();
    pit_.reset();
    if (model_ == Model::Apogey || model_ == Model::Mikrosha) {
      pit_.gate(0, true);
      pit_.gate(1, true);
      pit_.gate(2, true);
    }
    synth_.clear();
    deck_.stop(false);
  }

  [[nodiscard]] std::uint32_t low_shadow_size() const { return 0x1000; }

  [[nodiscard]] std::uint8_t low_rom(std::uint16_t address) const {
    switch (model_) {
    case Model::Radio86:
    case Model::Radio16: return rom_[address & 0x0FFF];
    case Model::Mikrosha: return rom_[address & 0x07FF];
    case Model::Apogey:
      if (address < 0x0800) {
        return rom_[0x0800 + (address & 0x07FF)];
      }
      return rom_[address & 0x0FFF];
    }
    return 0xFF;
  }

  [[nodiscard]] bool is_ram_address(std::uint16_t address) const {
    if (static_cast<std::size_t>(address) >= ram_size_) {
      return false;
    }
    if (shadow_ && address < low_shadow_size()) {
      return false;
    }
    return true;
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (shadow_ && address >= 0xF000) {
      shadow_ = false;
    }
    if (shadow_ && address < low_shadow_size()) {
      return low_rom(address);
    }
    switch (model_) {
    case Model::Radio86:
    case Model::Radio16:
      if (address < ram_size_) {
        return ram_[address];
      }
      if (model_ == Model::Radio16 && address >= 0x4000 && address < 0x8000) {
        return 0xFF;
      }
      if (address >= 0x8000 && address < 0xA000) {
        return static_cast<std::uint8_t>(ppi1_.read(static_cast<int>(address & 3)));
      }
      if (address >= 0xC000 && address < 0xE000) {
        return crtc_.read(static_cast<int>(address & 1));
      }
      if (address >= 0xF000) {
        return rom_[address & 0x0FFF];
      }
      return 0xFF;
    case Model::Mikrosha:
      if (address < 0x8000) {
        return ram_[address];
      }
      if (address >= 0xC000 && address < 0xC800) {
        return static_cast<std::uint8_t>(ppi1_.read(static_cast<int>(address & 3)));
      }
      if (address >= 0xC800 && address < 0xD000) {
        return static_cast<std::uint8_t>(ppi2_.read(static_cast<int>(address & 3)));
      }
      if (address >= 0xD000 && address < 0xD800) {
        return crtc_.read(static_cast<int>(address & 1));
      }
      if (address >= 0xD800 && address < 0xE000) {
        return pit_.read(static_cast<int>(address & 3));
      }
      if (address >= 0xE000 && address < 0xF800) {
        return 0xFF;
      }
      if (address >= 0xF800) {
        return rom_[address - 0xF800];
      }
      return 0xFF;
    case Model::Apogey:
      if (address < ram_size_) {
        return ram_[address];
      }
      if (address >= 0xEC00 && address < 0xED00) {
        return pit_.read(static_cast<int>(address & 3));
      }
      if (address >= 0xED00 && address < 0xEE00) {
        return static_cast<std::uint8_t>(ppi1_.read(static_cast<int>(address & 3)));
      }
      if (address >= 0xEF00 && address < 0xF000) {
        return crtc_.read(static_cast<int>(address & 1));
      }
      if (address >= 0xF000) {
        return rom_[address & 0x0FFF];
      }
      return 0xFF;
    }
    return 0xFF;
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    switch (model_) {
    case Model::Radio86:
    case Model::Radio16:
      if (address < ram_size_) {
        ram_[address] = value;
        return;
      }
      if (address >= 0x8000 && address < 0xA000) {
        ppi1_.write(static_cast<int>(address & 3), value);
        return;
      }
      if (address >= 0xC000 && address < 0xE000) {
        crtc_.write(static_cast<int>(address & 1), value);
        return;
      }
      if (address >= 0xE000) {
        dma_.write(static_cast<std::uint16_t>(address - 0xE000), value);
        return;
      }
      return;
    case Model::Mikrosha:
      if (address < 0x8000) {
        ram_[address] = value;
        return;
      }
      if (address >= 0xC000 && address < 0xC800) {
        ppi1_.write(static_cast<int>(address & 3), value);
        return;
      }
      if (address >= 0xC800 && address < 0xD000) {
        ppi2_.write(static_cast<int>(address & 3), value);
        return;
      }
      if (address >= 0xD000 && address < 0xD800) {
        crtc_.write(static_cast<int>(address & 1), value);
        return;
      }
      if (address >= 0xD800 && address < 0xE000) {
        pit_.write(static_cast<int>(address & 3), value);
        return;
      }
      if (address >= 0xF800) {
        dma_.write(static_cast<std::uint16_t>(address - 0xF800), value);
        return;
      }
      return;
    case Model::Apogey:
      if (address < ram_size_) {
        ram_[address] = value;
        return;
      }
      if (address >= 0xEC00 && address < 0xED00) {
        pit_.write(static_cast<int>(address & 3), value);
        update_speaker();
        return;
      }
      if (address >= 0xED00 && address < 0xEE00) {
        ppi1_.write(static_cast<int>(address & 3), value);
        return;
      }
      if (address >= 0xEF00 && address < 0xF000) {
        crtc_.write(static_cast<int>(address & 1), value);
        return;
      }
      if (address >= 0xF000 && address < 0xF100) {
        dma_.write(static_cast<std::uint16_t>(address - 0xF000), value);
        return;
      }
      return;
    }
  }

  [[nodiscard]] std::uint8_t peek_memory(std::uint16_t address) const {
    if (shadow_ && address < low_shadow_size()) {
      return low_rom(address);
    }
    switch (model_) {
    case Model::Radio86:
    case Model::Radio16:
      if (address < ram_size_) {
        return ram_[address];
      }
      if (address >= 0xF000) {
        return rom_[address & 0x0FFF];
      }
      return 0xFF;
    case Model::Mikrosha:
      if (address < 0x8000) {
        return ram_[address];
      }
      if (address >= 0xF800) {
        return rom_[address - 0xF800];
      }
      return 0xFF;
    case Model::Apogey:
      if (address < ram_size_) {
        return ram_[address];
      }
      if (address >= 0xF000) {
        return rom_[address & 0x0FFF];
      }
      return 0xFF;
    }
    return 0xFF;
  }

  [[nodiscard]] std::uint8_t cpu_fetch(std::uint16_t address) { return read_memory(address); }

  [[nodiscard]] std::uint8_t cpu_read(std::uint16_t address) {
    if (ram_access_hook_ && is_ram_address(address)) {
      ram_access_hook_(address, false);
    }
    return read_memory(address);
  }

  void cpu_write(std::uint16_t address, std::uint8_t value) {
    if (ram_access_hook_ && is_ram_address(address)) {
      ram_access_hook_(address, true);
    }
    write_memory(address, value);
  }

  [[nodiscard]] std::uint8_t cpu_input(std::uint8_t port) {
    if (model_ == Model::Apogey) {
      return 0xFF;
    }
    const auto address = static_cast<std::uint16_t>((static_cast<unsigned>(port) << 8) | port);
    return read_memory(address);
  }

  void cpu_output(std::uint8_t port, std::uint8_t value) {
    if (port_write_hook_) {
      port_write_hook_(port, value);
    }
    if (model_ == Model::Apogey) {
      return;
    }
    const auto address = static_cast<std::uint16_t>((static_cast<unsigned>(port) << 8) | port);
    write_memory(address, value);
  }

  // ---- timing ----
  void sync_crtc() {
    const std::int64_t target = master_time_ / kCharTicks;
    if (target > crtc_.time()) {
      crtc_.run_to(target);
    }
  }

  void advance_cpu_cycles(int cycles) {
    if (cycles <= 0) {
      return;
    }
    if (model_ == Model::Apogey) {
      for (int i = 0; i < cycles; ++i) {
        master_time_ += kCpuTicks;
        pit_.clock(0);
        pit_.clock(1);
        pit_.clock(2);
        update_speaker();
      }
    } else if (model_ == Model::Mikrosha) {
      for (int i = 0; i < cycles; ++i) {
        master_time_ += kCpuTicks;
        pit_.clock(2);
        update_speaker();
      }
    } else {
      master_time_ += static_cast<std::int64_t>(cycles) * kCpuTicks;
      update_speaker();
    }
  }

  // The Radio-86RK's speaker is on the 8080's INTE, and a program sounds it with EI and DI. The Mikrosha's is on the
  // timer's third channel, through a gate that port C opens. The Apogey's mixes all three channels.
  void update_speaker() {
    static constexpr int kLevels[4] = {-10000, -3333, 3333, 10000};
    int level = 0;
    if (model_ == Model::Apogey) {
      level = (pit_.output(0) ? 1 : 0) + (pit_.output(1) ? 1 : 0) + (pit_.output(2) ? 1 : 0);
    } else if (model_ == Model::Mikrosha) {
      constexpr int kSpeakerOpen = 0x02;
      const bool open = !ppi1_.dir_cl_input() && (ppi1_.port_c_latch() & kSpeakerOpen) != 0;
      level = open && pit_.output(2) ? 2 : 0;
    } else {
      level = cpu_.inte() ? 2 : 0;
    }
    if (level == speaker_level_) {
      return;
    }
    const int delta = kLevels[level] - kLevels[speaker_level_];
    speaker_level_ = level;
    const std::int64_t at = master_time_ - audio_base_master_;
    if (at >= 0 && delta != 0) {
      synth_.add_delta(static_cast<std::uint32_t>(at), delta, delta);
    }
  }

  // ---- the 8275 and 8257 hosts ----
  void crtc_drq(bool asserted) override { dma_.set_dreq(2, asserted); }
  void crtc_irq(bool asserted) override { crtc_irq_line_ = asserted; }
  void crtc_draw_character(int x, int y, int line_count, int char_code, int attr_code) override {
    if (x < 0 || y < 0 || y >= kFramebufferHeight) {
      return;
    }
    const std::uint8_t* charmap = chargen_.data();
    if (model_ == Model::Mikrosha) {
      charmap = chargen_.data() + (static_cast<std::size_t>(font_page_ & 1) * 0x400);
    } else if (model_ == Model::Apogey) {
      // EI and DI switch the character sets: MAME has GPA0 do it, Emu80 (V. Pykhonin) the 8080's INTE
      charmap = chargen_.data() + (cpu_.inte() ? 0x400 : 0);
    }
    const std::size_t base = static_cast<std::size_t>((line_count & 7) + (char_code << 3));
    std::uint8_t pixels = static_cast<std::uint8_t>(charmap[base % chargen_size_] ^ 0xFF);
    if ((attr_code & (1 << devices::i8275_attributes::kVsp)) != 0) {
      pixels = 0;
    }
    if ((attr_code & (1 << devices::i8275_attributes::kLten)) != 0) {
      pixels = 0xFF;
    }
    if ((attr_code & (1 << devices::i8275_attributes::kRvv)) != 0) {
      pixels = static_cast<std::uint8_t>(pixels ^ 0xFF);
    }
    const bool highlight = (attr_code & (1 << devices::i8275_attributes::kHlgt)) != 0;
    std::uint32_t* row = framebuffer_.data() + static_cast<std::ptrdiff_t>(y) * kFramebufferWidth + x;
    for (int i = 0; i < 6; ++i) {
      if (x + i >= kFramebufferWidth) {
        break;
      }
      row[i] = ((pixels >> (5 - i)) & 1) != 0 ? (highlight ? kHighlight : kWhite) : kBlack;
    }
  }

  std::uint8_t dma_memory_read(std::uint16_t address) override { return read_memory(address); }
  void dma_memory_write(std::uint16_t address, std::uint8_t value) override { write_memory(address, value); }
  std::uint8_t dma_io_read(int, std::uint16_t) override { return 0xFF; }
  void dma_io_write(int channel, std::uint16_t, std::uint8_t value) override {
    if (channel == 2) {
      crtc_.dack_write(value);
    }
  }
  void dma_verify(int, std::uint16_t) override {}
  void dma_hrq(bool asserted) override {
    cpu_.set_hold(asserted);
    dma_.set_hlda(asserted && cpu_.hlda());
  }
  void dma_tc(bool) override {}
  void dma_dack(int, bool) override {}

  // ---- the 8255's ports ----
  void ppi_a_output(int value) {
    if (model_ != Model::Mikrosha) {
      keyboard_mask_ = static_cast<std::uint8_t>(value ^ 0xFF);
    }
  }
  int ppi_a_input() {
    if (model_ == Model::Mikrosha) {
      polled_ = true;
      return keyboard_.read(keyboard_mask_);
    }
    return 0xFF;
  }
  int ppi_b_input() {
    if (model_ != Model::Mikrosha) {
      polled_ = true;
      return keyboard_.read(keyboard_mask_);
    }
    return 0xFF;
  }
  void ppi_b_output(int value) {
    if (model_ == Model::Mikrosha) {
      keyboard_mask_ = static_cast<std::uint8_t>(value ^ 0xFF);
    }
  }
  void ppi_c_output(int latch, bool, bool) {
    if (model_ == Model::Mikrosha) {
      constexpr int kTimerRuns = 0x04;
      pit_.gate(2, (latch & kTimerRuns) != 0);
    }
    tape_out_ = (latch & 0x01) != 0;
    if (deck_.recording()) {
      deck_.record_level(tape_out_, now());
    }
  }
  int ppi_c_pins() {
    polled_ = true;
    return keyboard_.port_c_pins(tape_input_high());
  }
  void aux_ppi_b_output(int value) { font_page_ = (value >> 7) & 1; }

  [[nodiscard]] std::int64_t now() const { return master_time_ / kCpuTicks; }

  [[nodiscard]] bool tape_input_high() {
    if (!deck_.playing()) {
      return true;
    }
    return deck_.ear_bit(now());
  }

  // ---- the debug hooks ----
  // Loader acceleration: the monitors time the tape's signal in tight loops; where the next edge
  // is further off than a few loop passes, those passes are made at once (the counter steps, the
  // tape moves on by the same time, and the edge itself is still met by the CPU's own loop). The
  // loop addresses are the monitors' tape byte reader (Radio-86RK, 16K and Apogey at FBBF/FBDD;
  // Mikrosha at FC32/FC56).
  void accelerate_loader(std::uint16_t pc) {
    if (!accelerate_ || !deck_.playing()) {
      return;
    }
    const std::int64_t t = now();
    if (model_ == Model::Mikrosha) {
      if (pc == 0xFC32) {
        if (deck_.ear_bit(t) != ((cpu_.E & 1) != 0)) {
          return;
        }
        const std::int64_t to_edge = deck_.cycles_to_next_edge(t);
        if (to_edge <= 0) {
          return;
        }
        const std::uint16_t hl = static_cast<std::uint16_t>((cpu_.H << 8) | cpu_.L);
        const std::int64_t available = (hl == 0 ? 65535 : static_cast<std::int64_t>(hl) - 1);
        const std::int64_t passes =
            std::min<std::int64_t>((to_edge - 1) / 84, available - 2);
        if (passes <= 0) {
          return;
        }
        const std::uint16_t next = static_cast<std::uint16_t>(hl - passes);
        cpu_.H = static_cast<std::uint8_t>(next >> 8);
        cpu_.L = static_cast<std::uint8_t>(next & 0xFF);
        cpu_.SP = static_cast<std::uint16_t>(cpu_.SP + 2 * passes);
        deck_.advance(t, passes * 84);
        return;
      }
      if (pc == 0xFC56) {
        const int b = cpu_.B;
        const int remaining = b == 0 ? 256 : b;
        if (remaining > 1) {
          const int passes = remaining - 1;
          cpu_.B = 1;
          cpu_.SP = static_cast<std::uint16_t>(cpu_.SP + 2 * passes);
          deck_.advance(t, passes * 25);
        }
        return;
      }
      return;
    }
    if (pc == 0xFBBF) {
      if (deck_.ear_bit(t) != ((cpu_.E & 1) != 0)) {
        return;
      }
      const std::int64_t to_edge = deck_.cycles_to_next_edge(t);
      if (to_edge <= 0) {
        return;
      }
      const std::int64_t available = cpu_.H == 0 ? 255 : static_cast<std::int64_t>(cpu_.H) - 1;
      const std::int64_t passes = std::min<std::int64_t>((to_edge - 1) / 75, available - 2);
      if (passes <= 0) {
        return;
      }
      cpu_.H = static_cast<std::uint8_t>(cpu_.H - passes);
      cpu_.SP = static_cast<std::uint16_t>(cpu_.SP + 2 * passes);
      deck_.advance(t, passes * 75);
      return;
    }
    if (pc == 0xFBDD) {
      const int b = cpu_.B;
      const int remaining = b == 0 ? 256 : b;
      if (remaining > 1) {
        const int passes = remaining - 1;
        cpu_.B = 1;
        cpu_.SP = static_cast<std::uint16_t>(cpu_.SP + 2 * passes);
        deck_.advance(t, passes * 25);
      }
    }
  }

  void instruction_start(std::uint16_t pc, bool interrupt) {
    if (accelerate_ && deck_.playing()) {
      accelerate_loader(pc);
    }
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      return;
    }
    if (trace_sink_) {
      if (interrupt) {
        trace_sink_({"====IRQ====", {}});
      }
      const devices::I8080Disassembly instruction = devices::disassemble_i8080(pc, [this](std::uint16_t at) {
        return peek_memory(at);
      });
      std::uint8_t bytes[3] = {};
      const int length = std::clamp(instruction.length, 1, 3);
      for (int i = 0; i < length; ++i) {
        bytes[i] = peek_memory(static_cast<std::uint16_t>(pc + i));
      }
      std::string line = hex_value(pc, 4) + "  " + hex_bytes(bytes, static_cast<std::size_t>(length), 2);
      while (line.size() < 15) {
        line += ' ';
      }
      line += "  " + instruction.text;
      const std::string registers =
          "A=" + hex_value(cpu_.A, 2) + " F=" + hex_value(cpu_.psw(), 2) + " BC=" + hex_value(cpu_.bc(), 4) +
          " DE=" + hex_value(cpu_.de(), 4) + " HL=" + hex_value(cpu_.hl(), 4) + " SP=" + hex_value(cpu_.SP, 4) +
          " PC=" + hex_value(cpu_.PC, 4) + " CY=" + std::to_string(cpu_.cycles);
      trace_sink_({line, registers});
    }
    if (exec_hook_) {
      exec_hook_(pc);
    }
    if (step_hook_) {
      step_hook_({pc, cpu_.SP, interrupt});
    }
  }

  // ---- the tape ----
  void tape_button(int button) {
    switch (button) {
    case 0:
      if (!deck_.loaded() || deck_.playing()) {
        deck_.play();
      } else {
        if (!deck_.blocks().empty() && deck_.current_block() >= 0 &&
            deck_.current_block() < static_cast<int>(deck_.blocks().size())) {
          const auto& block = deck_.blocks()[static_cast<std::size_t>(deck_.current_block())];
          deck_.set_ear_level(!block.levels.empty() ? block.levels[0] != 0 : block.initial_level);
        }
        deck_.play();
      }
      break;
    case 1: deck_.stop(); break;
    case 2: deck_.rewind(); break;
    case 3: deck_.skip_block(true); break;
    case 4: deck_.skip_block(false); break;
    case 5:
      if (deck_.recording()) {
        deck_.stop(false);
      } else {
        deck_.record();
      }
      break;
    default: break;
    }
  }

  void load_tape() {
    deck_.eject();
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value);
    }
  }

  [[nodiscard]] static std::vector<devices::TapeBlock> parse_tape(const std::vector<std::uint8_t>& image,
                                                                  const std::string& name) {
    const std::string ext = extension_of(name);
    if (devices::is_wav(image)) {
      return devices::read_wav(image);
    }
    if (devices::is_csw(image)) {
      return devices::read_csw(image);
    }
    if (ext == "wav") {
      return devices::read_wav(image);
    }
    if (ext == "csw") {
      return devices::read_csw(image);
    }
    devices::RkFormat format = devices::RkFormat::Rk20;
    if (ext == "rkm") {
      format = devices::RkFormat::Rk22;
    } else if (ext == "rk8") {
      format = devices::RkFormat::Rk60;
    } else if (ext == "gam" || ext == "g16" || ext == "pki") {
      format = devices::RkFormat::Gam;
    } else if (ext.empty() || ext == "rk" || ext == "rkr" || ext == "rka" || ext == "rku" || ext == "rks" ||
               ext == "rko" || ext == "rkp") {
      format = devices::RkFormat::Rk20;
    } else {
      throw std::runtime_error("Unrecognised tape image format: ." + ext);
    }
    return devices::read_rk_cas(image, format);
  }

  // ---- services ----
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    default: return nullptr;
    }
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot >= slots_.size()) {
      throw std::out_of_range("No such media slot");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      blocks = parse_tape(image, name);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kTapeSlot) {
      tapes_.set_current(index);
      load_tape();
    }
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == kTapeSlot) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
    }
  }
  std::vector<std::string> queue(std::size_t slot) const override {
    return slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    return slot == kTapeSlot ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"radio86rk"}; }

  bool light_on() const override { return deck_.playing() || deck_.recording(); }
  std::string light_label() const override { return "Tape"; }
  std::size_t media_slot() const override { return kTapeSlot; }
  bool loaded() const override { return deck_.loaded(); }
  bool playing() const override { return deck_.playing(); }
  int current_block() const override { return deck_.current_block(); }
  std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& block : deck_.blocks()) {
      std::string title;
      for (const auto& [kind, value] : block.info) {
        if (kind == devices::TapeInfo::Title) {
          title = value;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(block.type) : title);
    }
    return out;
  }
  double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / kTapeHz;
  }
  double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / kTapeHz;
  }
  Controls controls() const override {
    return {"Play Tape", "Stop Tape", "Rewind Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    return {{"A", cpu_.A, 8},
            {"F", cpu_.psw(), 8},
            {"AF", static_cast<std::uint64_t>((cpu_.A << 8) | cpu_.psw()), 16},
            {"B", cpu_.B, 8},
            {"C", cpu_.C, 8},
            {"BC", cpu_.bc(), 16},
            {"D", cpu_.D, 8},
            {"E", cpu_.E, 8},
            {"DE", cpu_.de(), 16},
            {"H", cpu_.H, 8},
            {"L", cpu_.L, 8},
            {"HL", cpu_.hl(), 16},
            {"SP", cpu_.SP, 16},
            {"PC", cpu_.PC, 16},
            {"SF", cpu_.SF ? 1u : 0u, 1},
            {"ZF", cpu_.ZF ? 1u : 0u, 1},
            {"HF", cpu_.HF ? 1u : 0u, 1},
            {"PF", cpu_.PF ? 1u : 0u, 1},
            {"CF", cpu_.CF ? 1u : 0u, 1},
            {"IFF", cpu_.IFF ? 1u : 0u, 1},
            {"Halted", cpu_.Halted ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto v8 = static_cast<std::uint8_t>(value & 0xFF);
    const auto v16 = static_cast<std::uint16_t>(value & 0xFFFF);
    if (name == "A") { cpu_.A = v8; return true; }
    if (name == "B") { cpu_.B = v8; return true; }
    if (name == "C") { cpu_.C = v8; return true; }
    if (name == "D") { cpu_.D = v8; return true; }
    if (name == "E") { cpu_.E = v8; return true; }
    if (name == "H") { cpu_.H = v8; return true; }
    if (name == "L") { cpu_.L = v8; return true; }
    if (name == "SP") { cpu_.SP = v16; return true; }
    if (name == "PC") { cpu_.PC = v16; return true; }
    if (name == "F") {
      cpu_.SF = (v8 & 0x80) != 0;
      cpu_.ZF = (v8 & 0x40) != 0;
      cpu_.HF = (v8 & 0x10) != 0;
      cpu_.PF = (v8 & 0x04) != 0;
      cpu_.CF = (v8 & 0x01) != 0;
      return true;
    }
    if (name == "AF") {
      cpu_.A = static_cast<std::uint8_t>(v16 >> 8);
      const std::uint8_t f = static_cast<std::uint8_t>(v16 & 0xFF);
      cpu_.SF = (f & 0x80) != 0;
      cpu_.ZF = (f & 0x40) != 0;
      cpu_.HF = (f & 0x10) != 0;
      cpu_.PF = (f & 0x04) != 0;
      cpu_.CF = (f & 0x01) != 0;
      return true;
    }
    if (name == "BC") { cpu_.set_bc(v16); return true; }
    if (name == "DE") { cpu_.set_de(v16); return true; }
    if (name == "HL") { cpu_.set_hl(v16); return true; }
    if (name == "SF") { cpu_.SF = value != 0; return true; }
    if (name == "ZF") { cpu_.ZF = value != 0; return true; }
    if (name == "HF") { cpu_.HF = value != 0; return true; }
    if (name == "PF") { cpu_.PF = value != 0; return true; }
    if (name == "CF") { cpu_.CF = value != 0; return true; }
    if (name == "IFF") { cpu_.IFF = value != 0; return true; }
    if (name == "Halted") { cpu_.Halted = value != 0; return true; }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_.cycles; }
  [[nodiscard]] std::string cpu_name() const override { return "8080"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    const auto instruction = devices::disassemble_i8080(static_cast<std::uint16_t>(address), [this](std::uint16_t at) {
      return peek_memory(at);
    });
    return {instruction.text, instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "8080 PC, opcode bytes, instruction; A F BC DE HL SP PC CY";
  }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_sink_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_hook_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  // ---- state ----
  Model model_;
  std::string model_name_;
  ControllerDefinition controller_;
  Keyboard keyboard_;
  CpuLink cpu_link_;
  Cpu cpu_;
  Radio86TapeHost tape_host_;
  devices::TapeDeck deck_;
  MainPpiPorts ppi1_ports_;
  AuxPpiPorts ppi2_ports_;
  devices::Ppi8255<MainPpiPorts> ppi1_;
  devices::Ppi8255<AuxPpiPorts> ppi2_;
  devices::I8253 pit_;
  devices::I8257 dma_;
  devices::I8275 crtc_;
  devices::StereoSynth synth_;
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;

  std::array<std::uint8_t, kRamCapacity> ram_{};
  std::array<std::uint8_t, kRomCapacity> rom_{};
  std::array<std::uint8_t, kChargenCapacity> chargen_{};
  std::array<std::uint32_t, kFramebufferWidth * kFramebufferHeight> framebuffer_{};
  std::size_t ram_size_ = 0x8000;
  std::size_t rom_size_ = kRomCapacity;
  std::size_t chargen_size_ = 1024;

  bool shadow_ = true;
  std::uint8_t keyboard_mask_ = 0;
  int font_page_ = 0;
  bool tape_out_ = false;
  bool polled_ = false;
  bool power_held_ = false;
  bool reset_held_ = false;
  bool accelerate_ = true;
  bool crtc_irq_line_ = false;
  std::int64_t master_time_ = 0;
  std::int64_t frame_start_master_ = 0;
  std::int64_t audio_base_master_ = 0;
  int speaker_level_ = 0;
  std::int64_t pit_clock_accum_ = 0;

  std::vector<MediaSlot> slots_;
  static constexpr std::size_t kTapeSlot = 0;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::vector<std::size_t> tape_buttons_;
  std::array<std::uint8_t, 6> tape_held_{};
  std::size_t reset_button_ = 0;
  std::size_t power_button_ = 0;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;

  BusDomain bus_domain_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain chargen_domain_{"Character ROM", std::span<std::uint8_t>{}, false};
  std::array<MemoryDomain*, 4> domains_{};
};

// ---- the link and host definitions ----
std::string_view BusDomain::name() const { return "System Bus"; }
std::uint8_t BusDomain::peek(std::uint64_t address) const {
  return machine_->peek_memory(static_cast<std::uint16_t>(address));
}
void BusDomain::poke(std::uint64_t address, std::uint8_t value) {
  machine_->write_memory(static_cast<std::uint16_t>(address), value);
}

std::uint8_t CpuLink::fetch(std::uint16_t address) { return machine_->cpu_fetch(address); }
std::uint8_t CpuLink::read(std::uint16_t address) { return machine_->cpu_read(address); }
void CpuLink::write(std::uint16_t address, std::uint8_t value) { machine_->cpu_write(address, value); }
std::uint8_t CpuLink::input(std::uint8_t port) { return machine_->cpu_input(port); }
void CpuLink::output(std::uint8_t port, std::uint8_t value) { machine_->cpu_output(port, value); }
void CpuLink::instruction_start(std::uint16_t pc, bool interrupt) { machine_->instruction_start(pc, interrupt); }

std::int64_t Radio86TapeHost::total_cycles() const { return machine_->now(); }

void MainPpiPorts::ppi_port_a_output(int value) { machine_->ppi_a_output(value); }
int MainPpiPorts::ppi_port_a_input() { return machine_->ppi_a_input(); }
int MainPpiPorts::ppi_port_b_input() { return machine_->ppi_b_input(); }
void MainPpiPorts::ppi_port_b_output(int value) { machine_->ppi_b_output(value); }
void MainPpiPorts::ppi_port_c_output(int latch, bool lower_out, bool upper_out) {
  machine_->ppi_c_output(latch, lower_out, upper_out);
}
int MainPpiPorts::ppi_port_c_pins() { return machine_->ppi_c_pins(); }
void AuxPpiPorts::ppi_port_b_output(int value) { machine_->aux_ppi_b_output(value); }

class Radio86RkFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "radio86rk",
        "",
        "Radio-86RK",
        "Radio-86RK",
        "Vitrine contributors",
        "The Soviet 8080-based home computer family: the Radio-86RK (32K and 16K), Mikrosha, Apogey BK-01 and "
        "Partner 01.01, "
        "with the 8275 CRT controller and 8257 DMA display and cassette tape loading.",
        "Radio magazine", 1986};
    return kInfo;
  }

  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Soviet KR580VM80A (an Intel 8080), 1.78 MHz", "Intel 8275 CRTC and 8257 DMA", "beeper", "32K",
         "cassette"},
        {"Radio-86RK 16K", "", "", "", "16K", ""},
        {"Apogey BK-01", "", "", "Intel 8253 timer", "64K", ""},
        {radio86rk::kPartnerModel, "Soviet KR580VM80A (an Intel 8080), 2 MHz",
         "Intel 8275 CRTC and 8257 DMA; MCPG colour board, 8 colours", "beeper, Intel 8253 timer", "64K",
         "cassette, 5.25-inch disks"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The machine: the Radio-86RK (32K, the default; 16K), the Mikrosha, the Apogey BK-01 or "
                      "the Partner 01.01.",
                      "Radio-86RK",
                      {{"Radio-86RK", "Radio-86RK (32K)"},
                       {"Radio-86RK 16K", "Radio-86RK (16K)"},
                       {"Mikrosha", "Mikrosha"},
                       {"Apogey BK-01", "Apogey BK-01"},
                       {radio86rk::kPartnerModel, "Partner 01.01"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The monitor's tape input routine takes each block's bytes straight from the RK image instead "
                      "of waiting for the signal's timing loops; the memory loaded is identical. Off, it loads in "
                      "real time.",
                      true);
      schema.add_bool("disks", "Floppy controller", "The module for two disk drives, with its own ROM.", true)
          .for_models({radio86rk::kPartnerModel});
      schema.add_bool("colour_board", "Colour board",
                      "The MCPG module: characters of a program's own in eight colours, and three voices.", true)
          .for_models({radio86rk::kPartnerModel});
      return schema;
    }();
    return kSync;
  }
  [[nodiscard]] const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The beeper and the colour board's three voices.", 50, 0, 100)
          .for_models({radio86rk::kPartnerModel});
      schema.add_int("tape_volume", "Tape output volume", "The signal that goes to the cassette recorder.", 0, 0, 100)
          .for_models({radio86rk::kPartnerModel});
      return schema;
    }();
    return kSettings;
  }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using Status = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFamily{
        {"radio86rk.bios",
         "Radio-86RK monitor ROM (bios.rom, 2K)",
         true,
         {{"8f3d472203e550e9854dd79e1f44628635581ed0", 2048, "Radio-86RK monitor ROM (bios.rom)", Status::Ideal}}},
        {"radio86rk.bios16",
         "Radio-86RK 16K monitor ROM (rk86.16k, 2K)",
         false,
         {{"90d6af571049a7c8748eac03541e921eac3f70c5", 2048, "Radio-86RK 16K monitor ROM (rk86.16k)",
           Status::Ideal}}},
        {"radio86rk.chargen",
         "Radio-86RK character generator ROM (radio86.fnt, 1K)",
         true,
         {{"8652787603bee9b4da204745e3b2aa07a4783dfc", 1024, "Radio-86RK character ROM (radio86.fnt)",
           Status::Ideal}}},
        {"mikrosha.bios",
         "Mikrosha monitor ROM (mikrosha.rom, 2K)",
         false,
         {{"94b1baad0a419145939a891ff51f4324e8e4ddd2", 2048, "Mikrosha monitor ROM (mikrosha.rom)",
           Status::Ideal}}},
        {"mikrosha.chargen",
         "Mikrosha character generator ROM (mikrosha.fnt, 2K)",
         false,
         {{"b5bf9abc0fff75b1aba709a7f08b23d4a89bb04b", 2048, "Mikrosha character ROM (mikrosha.fnt)",
           Status::Ideal}}},
        {"apogee.bios",
         "Apogey BK-01 monitor ROM (apogee.rom, 4K)",
         false,
         {{"6a868371c7980f92c2fc9ced921517209f197375", 4096, "Apogey BK-01 monitor ROM (apogee.rom)",
           Status::Ideal}}},
        {"apogee.chargen",
         "Apogey BK-01 character generator ROM (apogee.fnt, 2K)",
         false,
         {{"82c5aca63ada5e4533eb0516384aaa7b77a1f8e2", 2048, "Apogey BK-01 character ROM (apogee.fnt)",
           Status::Ideal}}},
    };
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      auto list = kFamily;
      const auto partner = radio86rk::partner_firmware();
      list.insert(list.end(), partner.begin(), partner.end());
      return list;
    }();
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    if (params.sync_settings.get_string("model") == radio86rk::kPartnerModel) {
      return radio86rk::make_partner(params);
    }
    return std::make_unique<Radio86Rk>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return radio86rk::Keyboard::bindings();
  }
};

} // namespace

const emu::CoreFactory& radio86rk_factory() {
  static const Radio86RkFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
