// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pet/pet.h"

#include "common/hash.h"
#include "cores/pet/keyboard.h"
#include "cores/pet/media.h"
#include "cores/pet/superpet.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/cpu/m6809/m6809.h"
#include "devices/cpu/m6809/m6809_disassembler.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/io/via6522/via6522.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/core.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace vitrine::cores {
namespace {

using namespace emu;
using namespace pet;
constexpr int kClock = 1'000'000;
constexpr std::uint32_t kBlack = 0xff000000;
constexpr std::uint32_t kGreen = 0xff64ef80;
constexpr std::uint32_t kWhite = 0xffdce6ff;  // the 2001's P4 tube: a bluish white

struct Model {
  const char* id;
  const char* label;
  int basic;
  int ram_kb;
  bool crtc;
  bool wide;
  bool pal;
  int expansion_kb;
  bool pla = false;            // the 8296: 128K whose map two logic arrays make
  bool two_processors = false; // the SuperPET
};

constexpr Model kModels[]{
    {"2001", "PET 2001", 1, 8, false, false, false, 0},
    {"2001n", "PET 2001N", 2, 32, false, false, false, 0},
    {"3032", "CBM 3032", 2, 32, false, false, true, 0},
    {"4032", "CBM 4032", 4, 32, true, false, true, 0},
    {"8032", "CBM 8032", 4, 32, true, true, true, 0},
    {"8096", "CBM 8096", 4, 32, true, true, true, 64},
    {"8296", "CBM 8296", 4, 32, true, true, true, 64, true},
    {"superpet", "SuperPET", 4, 32, true, true, true, 0, false, true},
};

struct Configuration {
  const Model& model;
  bool pal;
  bool business;
  bool snow;
  bool accelerate_tape;
  std::string drive;
  bool execudesk;
  int ram_kb;

  explicit Configuration(const SettingsValues& settings)
      : model(*std::ranges::find(kModels, settings.get_string("model"), &Model::id)),
        pal(settings.get_string("video") == "auto" || model.pla ? model.pal : settings.get_string("video") == "50"),
        business(model.wide || (model.basic != 1 && settings.get_string("keyboard") == "business")),
        snow(model.basic == 1 && settings.get_bool("snow")), accelerate_tape(settings.get_bool("accelerate_loaders")),
        drive(settings.get_string("drive")), execudesk(model.pla && settings.get_string("roms") == "ExecuDesk"),
        ram_kb(model.ram_kb) {
    if (!model.crtc && settings.get_string("ram") != "auto") {
      ram_kb = std::stoi(settings.get_string("ram"));
    }
  }

  [[nodiscard]] int frame_cycles() const { return line_cycles() * field_lines(); }
  [[nodiscard]] int line_cycles() const { return !model.crtc ? 64 : model.pla ? 59 : model.wide && pal ? 51 : 50; }
  [[nodiscard]] int field_lines() const {
    if (model.pla) {
      return 339;
    }
    return !model.crtc ? (pal ? 312 : 260) : !pal ? 333 : model.wide ? 392 : 400;
  }
  [[nodiscard]] int char_pixels() const { return model.wide ? 16 : 8; }
  [[nodiscard]] int screen_bytes() const { return model.pla ? 8192 : model.wide ? 2048 : 1024; }
  [[nodiscard]] std::string editor() const {
    if (model.pla) {
      return execudesk ? "edit8296ed" : "edit8296";
    }
    if (model.basic == 1) {
      return "edit1";
    }
    if (model.basic == 2) {
      return business ? "edit2b" : "edit2g";
    }
    const std::string family = model.wide ? "edit480b" : business ? "edit440b" : "edit440g";
    return family + (pal ? "50" : "60");
  }
};

devices::CrtMonitor::Profile monitor_profile(const Configuration& config) {
  const int pixels = config.char_pixels();
  const int hsync = config.model.pla ? 44 : config.model.crtc ? (config.model.wide && config.pal ? 40 : 41) : 52;
  const int picture_start = config.model.crtc ? 0 : 6;
  const int vertical = config.model.pla ? 300 : !config.model.crtc ? 224 : config.pal ? 320 : 290;
  return devices::CrtMonitor::Profile::c1702({
      kClock * pixels,
      config.line_cycles() * pixels,
      config.field_lines(),
      (config.model.crtc ? 8 : 5) * pixels,
      config.pal,
      (config.line_cycles() + picture_start - hsync) * pixels,
      40 * pixels,
      (config.field_lines() + (config.model.crtc ? 0 : 20) - vertical) % config.field_lines(),
      config.model.wide || config.model.crtc ? 250 : 200,
  });
}

constexpr struct Firmware {
  const char* id;
  const char* file;
  int size;
  const char* sha1;
} kFirmware[]{
#include "cores/pet/firmware.inc"
};

class PetCore;

struct CpuLink {
  PetCore& core;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};

// The SuperPET's 6809, whose accesses each take the machine through one of its cycles.
struct Link6809 {
  PetCore& core;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
};

SuperPet::Switch switch_of(const std::string& name) {
  return name == "Program"                ? SuperPet::Switch::Program
         : name == "6502" || name == "On" ? SuperPet::Switch::High
                                          : SuperPet::Switch::Low;
}

class PetCore final : public Core,
                      private MemoryDomains,
                      private Debuggable,
                      private Disassembler,
                      private Tracer,
                      private ExecHooks,
                      private OnScreenKeyboard,
                      private MediaBay,
                      private TapeDeckStatus,
                      private DriveLight,
                      private DriveActivity {
public:
  explicit PetCore(const CoreCreateParams& params)
      : config_(params.sync_settings), matrix_(config_.business ? kBusinessMatrix : kGraphicsMatrix),
        width_(48 * config_.char_pixels()), picture_(static_cast<std::size_t>(width_ * kHeight), kBlack),
        ram_(static_cast<std::size_t>(config_.ram_kb * 1024)),
        expansion_(static_cast<std::size_t>(config_.model.expansion_kb * 1024)), monitor_(monitor_profile(config_)),
        upper_(config_.model.pla ? std::size_t{0x8000} : std::size_t{0}), ram_domain_("RAM", ram_),
        screen_domain_("Screen RAM", screen()), upper_domain_("RAM - 8000-FFFF", upper_),
        expansion_domain_("RAM - Expansion", expansion_) {
    tape_pulses_.reserve(kTapePulseCapacity);
    rom_.fill(0xff);
    const auto version = std::to_string(config_.model.basic);
    const auto basic_size = config_.model.basic == 4 ? 0x3000 : 0x2000;
    load_rom(params, "basic" + version, std::span(rom_).subspan(0x5000 - basic_size, basic_size));
    load_rom(params, config_.editor(), std::span(rom_).subspan(0x5000, config_.execudesk ? 0x1000 : 0x800));
    if (config_.execudesk) {
      load_rom(params, "oracle", std::span(rom_).first(0x1000));
      load_rom(params, "paperclip", std::span(rom_).subspan(0x1000, 0x1000));
    }
    load_rom(params, "kernal" + version, std::span(rom_).subspan(0x6000, 0x1000));
    const bool early = config_.model.basic == 1;
    if (config_.model.two_processors) {
      load_rom(params, "char8296", chars_); // (the second half has ASCII and APL's characters)
      superpet_ = std::make_unique<SuperPet>(switch_of(params.sync_settings.get_string("processor")),
                                             switch_of(params.sync_settings.get_string("window_ram")));
      constexpr std::array kRoms{"waterloo_a", "waterloo_b", "waterloo_c", "waterloo_d", "waterloo_e", "waterloo_f"};
      for (std::size_t i = 0; i < kRoms.size(); ++i) {
        load_rom(params, kRoms[i], std::span(superpet_->rom).subspan(i * 0x1000, i == 4 ? 0x800 : 0x1000));
      }
    } else {
      load_rom(params, early ? "char1" : "char2", std::span(chars_).first(0x800));
      std::copy_n(chars_.begin(), 0x800, chars_.begin() + 0x800);
    }

    for (auto* pia : {&pia1_, &pia2_}) {
      pia->irq_delay = 1;
      pia->read_strobe_delay = 1;
      pia->read_restore_delay = 2;
      pia->write_strobe_delay = 1;
      pia->write_restore_delay = 2;
    }
    via_.set_shift_register(true);
    make_units(params);
    synth_.set_rates(kClock, kAudioSampleRate);
    // Prime the synth's output buffer for a frame that rounds up to an extra sample.
    synth_.end_frame(static_cast<std::uint32_t>(config_.frame_cycles() + 21));
    synth_.clear();
    for (const auto& row : matrix_) {
      for (const auto key : row) {
        if (!key.empty()) {
          controller_.add_button(control(key), "Keyboard");
        }
      }
    }
    controller_.add_button("Key Shift Lock", "Keyboard");
    for (const auto* name : kTransport)
      controller_.add_button(name, "Tape");
    controller_.add_button("Reset", "Machine");
    controller_.add_button("Power", "Machine");
    // the 2001's 9" tube is white (P4); the later 12" ones are green
    ink_ = std::string_view(config_.model.id) == "2001" ? kWhite : kGreen;
    monitor_.set_tube(ink_ == kGreen ? devices::CrtMonitor::Tube::Green : devices::CrtMonitor::Tube::Colour);
    put_settings(params.settings);
    power_on();
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_; }
  [[nodiscard]] Rational refresh_rate() const override { return Rational(kClock, config_.frame_cycles()); }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override {
    const bool analog = settings.get_string("display") == "CRT";
    if (analog != analog_)
      monitor_.reset();
    analog_ = analog;
  }
  [[nodiscard]] VideoView video() const override {
    if (analog_) {
      return {monitor_.picture().data(),
              monitor_.width(),
              monitor_.height(),
              monitor_.width(),
              monitor_.width(),
              monitor_.virtual_height(),
              2};
    }
    return {picture_.data(), width_, kHeight, width_, width_, width_ * 3 / 4};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const auto reset = input.pressed(controller_.buttons().size() - 2);
    const auto power = input.pressed(controller_.buttons().size() - 1);
    if (power && !power_held_) {
      power_on();
    } else if (reset && !reset_held_) {
      reset_board();
    }
    power_held_ = power;
    reset_held_ = reset;
    latch_keys(input);
    latch_transport(input);
    quick_load();
    polled_ = false;
    if (flags.render_video && !analog_) {
      std::ranges::fill(picture_, kBlack);
    }
    render_ = flags.render_video;
    if (superpet_) {
      run_superpet();
    } else {
      for (int i = 0; i < config_.frame_cycles(); ++i) {
        clock(i, flags.render_video);
      }
    }
    if (flags.render_video && analog_)
      monitor_.end_frame();
    const auto samples = synth_.end_frame(static_cast<std::uint32_t>(config_.frame_cycles()));
    audio_ = flags.render_audio ? samples : std::span<const std::int16_t>{};
    ++counters_.frame;
    counters_.is_lag = !polled_;
    counters_.lag_count += counters_.is_lag;
    return {counters_.is_lag, static_cast<std::uint64_t>(config_.frame_cycles())};
  }

  void sync_state(StateArchive& ar) override {
    ar.section("pet", 2, [&] {
      ar.sync_array("RAM", std::span(ram_));
      ar.sync_array("Expansion", std::span(expansion_));
      ar.sync_array("Screen", std::span(screen_));
      if (config_.model.pla) {
        ar.sync_array("Upper", std::span(upper_));
      }
      ar.sync_array("Keys", std::span(keys_));
      ar.sync("Cycles", cycles_);
      ar.sync("Frame", counters_.frame);
      ar.sync("LagCount", counters_.lag_count);
      ar.sync("Lag", counters_.is_lag);
      ar.sync("PowerHeld", power_held_);
      ar.sync("ResetHeld", reset_held_);
      ar.sync("ShiftLock", shift_lock_);
      ar.sync("ShiftLockHeld", shift_lock_held_);
      ar.sync("DiscreteClock", discrete_clock_);
      ar.sync("CrtcIndex", crtc_index_);
      ar.sync("BankControl", bank_control_);
      ar.sync("AudioLevel", audio_level_);
      ar.sync("InterruptEntry", interrupt_entry_);
      ar.sync("TapeKey", tape_key_);
      ar.sync("TapeMotor", tape_motor_);
      ar.sync("TapeLevel", tape_level_);
      ar.sync_array("TransportHeld", std::span(transport_held_));
      if (ar.section_version() >= 2) {
        ar.sync("TapeRecording", tape_recording_);
        ar.sync("TapeRecordLevel", tape_record_level_);
        ar.sync("TapeRecordedEdge", tape_recorded_edge_);
        ar.sync("TapeRecordLastEdge", tape_record_last_edge_);
        std::vector<std::uint8_t> pulse_bytes;
        if (ar.is_reading()) {
          ar.sync_vector("TapePulses", pulse_bytes);
          tape_pulses_.clear();
          if ((pulse_bytes.size() % 4) != 0 || pulse_bytes.size() / 4 > kTapePulseCapacity) {
            throw StateError("Invalid PET tape recording");
          }
          tape_pulses_.reserve(pulse_bytes.size() / 4);
          for (std::size_t i = 0; i < pulse_bytes.size(); i += 4) {
            const std::uint32_t pulse = static_cast<std::uint32_t>(pulse_bytes[i]) |
                                        (static_cast<std::uint32_t>(pulse_bytes[i + 1]) << 8) |
                                        (static_cast<std::uint32_t>(pulse_bytes[i + 2]) << 16) |
                                        (static_cast<std::uint32_t>(pulse_bytes[i + 3]) << 24);
            tape_pulses_.push_back(pulse);
          }
        } else {
          pulse_bytes.reserve(tape_pulses_.size() * 4);
          for (const std::uint32_t pulse : tape_pulses_) {
            pulse_bytes.push_back(static_cast<std::uint8_t>(pulse));
            pulse_bytes.push_back(static_cast<std::uint8_t>(pulse >> 8));
            pulse_bytes.push_back(static_cast<std::uint8_t>(pulse >> 16));
            pulse_bytes.push_back(static_cast<std::uint8_t>(pulse >> 24));
          }
          ar.sync_vector("TapePulses", pulse_bytes);
        }
      }
      ar.sync("QuickLoad", quick_load_pending_);
      if (superpet_) {
        superpet_->sync_state(ar);
        cpu6809_.sync_state(ar);
        ar.sync("Running6809", running_6809_);
        ar.sync("Over", over_);
      }
      ar.section("tapes", 1, [&] {
        tapes_.sync_state(ar, "PET tape");
        if (ar.is_reading())
          rebind_tape();
        deck_.sync_state(ar);
      });
      ar.section("drives", 3, [&] {
        disks_.sync_state(ar, "PET drive 8");
        if (ar.section_version() >= 3) {
          second_disks_.sync_state(ar, "PET drive 8, unit 1");
          ar.sync("Unit", unit_);
          if (unit_ < -1 || unit_ > 2 || (unit_ >= 0 && !units_[static_cast<std::size_t>(unit_)])) {
            throw StateError("Invalid PET disk unit");
          }
        } else {
          unit_ = -1;
        }
        if (unit() != nullptr) {
          for (auto* disks : {&disks_, &second_disks_}) {
            for (auto& entry : disks->entries()) {
              entry.value.tracks->sync_writes(ar);
            }
          }
        } else if (ar.section_version() >= 2) {
          // the disks saved to since they went in: their images, as SAVE left them
          for (auto& entry : disks_.entries()) {
            auto changed = entry.value.changed;
            ar.sync("Changed", changed);
            if (changed) {
              auto image = entry.value.image;
              ar.sync_vector("Image", image);
              if (ar.is_reading()) {
                auto original = std::move(entry.value.original);
                auto ext = entry.value.ext;
                entry.value = read_disk(image, "disk." + ext);
                entry.value.original = std::move(original);
                entry.value.changed = true;
              }
            } else if (ar.is_reading() && entry.value.changed) {
              // saved to after this state: back as it went in
              auto ext = entry.value.ext;
              entry.value = read_disk(entry.value.original, "disk." + ext);
            }
          }
        }
        if (ar.is_reading())
          rebind_disks();
        if (unit() != nullptr)
          unit()->sync_state(ar);
        else
          ieee_.sync_state(ar);
      });
      ar.section("programs", 1, [&] { programs_.sync_state(ar, "PET program"); });
      ar.section("pia1", 1, [&] { pia1_.sync_state(ar); });
      ar.section("pia2", 1, [&] { pia2_.sync_state(ar); });
      via_.sync_state(ar);
      crtc_.sync_state(ar);
      cpu_.sync_state(ar);
      synth_.sync_state(ar);
      monitor_.sync_state(ar);
    });
    if (ar.is_reading()) {
      audio_ = {};
    }
  }

  // ---- the 6809's cycles ----
  std::uint8_t read_6809(std::uint16_t address) {
    const auto beam = start_cycle();
    const auto value = read(address);
    end_cycle(over_++, render_, beam);
    return value;
  }
  void write_6809(std::uint16_t address, std::uint8_t value) {
    const auto beam = start_cycle();
    write(address, value);
    end_cycle(over_++, render_, beam);
  }
  void start_6809(std::uint16_t pc) {
    if (exec_hook_ || step_hook_ || trace_sink_)
      trace(pc);
    interrupt_entry_ = false;
  }
  void interrupt_6809() { interrupt_entry_ = true; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (superpet_ && superpet_->is_port(address)) {
      return superpet_->peek_port(address);
    }
    if (running_6809_ && superpet_->is_rom(address)) {
      return superpet_->rom_at(address);
    }
    if (const auto* byte = ram_byte(address)) {
      return *byte;
    }
    if (is_io(address)) {
      auto value = std::uint8_t{0xff};
      if (address & 0x10)
        value &= pia1_.peek(address & 3);
      if (address & 0x20)
        value &= pia2_.peek(address & 3);
      if (address & 0x40)
        value &= via_.peek(address & 15);
      if (config_.model.crtc && (address & 0x81) == 0x81)
        value &= crtc_data();
      return value;
    }
    return address >= 0x9000 ? rom_[address - 0x9000] : 0xff;
  }

  std::uint8_t read(std::uint16_t address) {
    if (superpet_ && superpet_->is_port(address)) {
      return superpet_->read_port(address);
    }
    if (const auto* byte = ram_byte(address)) {
      if (ram_hook_ && !cpu_.sync())
        ram_hook_(address, false);
      return *byte;
    }
    if (!is_io(address)) {
      return peek(address);
    }
    auto value = std::uint8_t{0xff};
    if (address & 0x10) {
      if ((address & 3) == 2 && (pia1_.b.control & 4) != 0 && key_row() < keys_.size()) {
        polled_ = true;
      }
      value &= pia1_.read(address & 3, cycles_);
    }
    if (address & 0x20)
      value &= pia2_.read(address & 3, cycles_);
    if (address & 0x40)
      value &= via_.read(address & 15);
    if (config_.model.crtc && (address & 0x81) == 0x81)
      value &= crtc_data();
    return value;
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (config_.model.pla) {
      write_8296(address, value);
      return;
    }
    if (superpet_ && superpet_->is_port(address)) {
      if (port_hook_)
        port_hook_(address, value);
      superpet_->write_port(address, value);
      choose_processor();
      return;
    }
    if (superpet_ && superpet_->is_window(address) && !superpet_->writable()) {
      return;
    }
    if (!expansion_.empty() && address == 0xfff0) {
      bank_control_ = value;
      return;
    }
    if (auto* byte = ram_byte(address)) {
      if (ram_hook_)
        ram_hook_(address, true);
      const auto protect = address < 0xc000 ? 1 : 2;
      if (!expansion_mapped(address) || (bank_control_ & protect) == 0) {
        *byte = value;
      }
      snow_write_ = config_.snow && address >= 0x8000 && address < 0x8800;
      return;
    }
    if (is_io(address)) {
      write_io(address, value);
    }
  }

  void write_io(std::uint16_t address, std::uint8_t value) {
    if (port_hook_)
      port_hook_(address, value);
    if (address & 0x10)
      pia1_.write(address & 3, value, cycles_);
    if (address & 0x20)
      pia2_.write(address & 3, value, cycles_);
    if (address & 0x40)
      via_.write(address & 15, value);
    if (config_.model.crtc && (address & 0x80) != 0) {
      if ((address & 1) == 0)
        crtc_index_ = value & 31;
      crtc_.write_port((address & 1) << 8, value);
    }
  }

  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] bool crtc_has_split() const { return false; }
  [[nodiscard]] int crtc_split_address(int, int) const { return -1; }

private:
  static constexpr int kHeight = 282;
  static constexpr std::size_t kTapePulseCapacity = 8 * 1024 * 1024 / sizeof(std::uint32_t);
  static constexpr std::array<const char*, 6> kTransport{"Play Tape",       "Stop Tape",       "RTZ Tape",
                                                         "Next Tape Block", "Prev Tape Block", "Record Tape"};

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    std::size_t index;
    if (slot == 0) {
      auto tape = pet::read_tape(image, name, config_.accelerate_tape);
      if (tape.blocks.empty() &&
          !(image.size() == 20 && std::memcmp(image.data(), "C64-TAPE-RAW", 12) == 0 && image[13] == 3)) {
        throw std::runtime_error("The PET tape has no pulses");
      }
      index = tapes_.add(std::move(name), hash, std::move(tape));
      rebind_tape();
    } else if (slot == 1) {
      auto disk = unit() != nullptr ? pet::read_tracks(image, name) : read_disk(image, name);
      index = disks_.add(std::move(name), hash, std::move(disk));
      rebind_disks();
    } else if (slot == 3) {
      if (unit() == nullptr)
        throw std::runtime_error("The quick disk drive has one unit: choose one of Commodore's under Disk drive");
      index = second_disks_.add(std::move(name), hash, pet::read_tracks(image, name));
      rebind_disks();
    } else if (slot == 2) {
      auto program = read_prg(image, name);
      if (program.address + program.data.size() > ram_.size()) {
        throw std::runtime_error("The PRG load range must fit in the PET's main RAM");
      }
      index = programs_.add(std::move(name), hash, std::move(program));
    } else {
      throw std::runtime_error("Unknown PET media slot");
    }
    if (!current(slot))
      select(slot, index);
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == 0 && index != tapes_.current()) {
      tapes_.set_current(index);
      deck_.mount(tapes_.current_entry() ? &tapes_.current_entry()->value : nullptr);
      tape_key_ = tape_motor_ = false;
      tape_level_ = true;
      tape_recording_ = false;
      tape_recorded_edge_ = false;
    } else if (slot == 1 && index != disks_.current()) {
      disks_.set_current(index);
      mount_disk(0);
    } else if (slot == 3 && index != second_disks_.current()) {
      second_disks_.set_current(index);
      mount_disk(1);
    } else if (slot == 2 && index != programs_.current()) {
      programs_.set_current(index);
      quick_load_pending_ = programs_.current().has_value();
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (current(slot) == index)
      select(slot, std::nullopt);
    if (slot == 0) {
      tapes_.remove(index);
      rebind_tape();
    } else if (slot == 1) {
      disks_.remove(index);
      rebind_disks();
    } else if (slot == 3) {
      second_disks_.remove(index);
      rebind_disks();
    } else if (slot == 2)
      programs_.remove(index);
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == 0)
      return tapes_.names();
    if (slot == 1)
      return disks_.names();
    if (slot == 3)
      return second_disks_.names();
    return slot == 2 ? programs_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == 0)
      return tapes_.current();
    if (slot == 1)
      return disks_.current();
    if (slot == 3)
      return second_disks_.current();
    return slot == 2 ? programs_.current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    return (slot == 1 || slot == 3) && current(slot) ? std::optional(false) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == 0) {
      if (index == tapes_.current() && !tape_pulses_.empty()) {
        return Written{write_pet_tap(tape_pulses_), "tap"};
      }
    } else if (slot == 1 || slot == 3) {
      const auto& disks = slot == 1 ? disks_ : second_disks_;
      if (index >= disks.entries().size())
        return std::nullopt;
      const auto& disk = disks.entries()[index].value;
      if (disk.tracks)
        return disk.tracks->dirty ? std::optional(Written{write_tracks(disk), disk.ext}) : std::nullopt;
      if (!disk.changed)
        return std::nullopt;
      return Written{disk.image, disk.ext};
    }
    return std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != 0 || position >= deck_.blocks().size())
      return false;
    deck_.seek(static_cast<std::uint32_t>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == 0 && deck_.loaded() ? std::optional(static_cast<std::size_t>(current_block())) : std::nullopt;
  }

  [[nodiscard]] std::size_t media_slot() const override { return 0; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return tape_key_; }
  [[nodiscard]] bool tape_recording() const override { return tape_recording_; }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override { return BlankTape{pet::blank_tape(), "tap"}; }
  [[nodiscard]] int current_block() const override {
    return deck_.loaded() ? static_cast<int>(std::min<std::size_t>(deck_.block(), deck_.blocks().size() - 1)) : -1;
  }
  [[nodiscard]] double position_seconds() const override { return static_cast<double>(deck_.elapsed()) / kClock; }
  [[nodiscard]] double length_seconds() const override { return static_cast<double>(deck_.length()) / kClock; }
  [[nodiscard]] Controls controls() const override {
    return {kTransport[0], kTransport[1], kTransport[2], kTransport[3], kTransport[4], kTransport[5]};
  }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> result;
    for (const auto& block : deck_.blocks()) {
      std::string detail(devices::tape_block_type_name(block.type));
      if (!block.info.empty())
        detail += " - " + block.info.front().second;
      result.push_back(std::move(detail));
    }
    return result;
  }
  [[nodiscard]] bool light_on() const override { return disk_active() || tape_motor_; }
  [[nodiscard]] std::string light_label() const override { return disk_active() ? "Disk" : "Tape"; }
  [[nodiscard]] std::vector<Drive> drives() const override {
    if (const auto* u = unit()) {
      return {{"5.25inch", u->motor(0), disks_.current().has_value(), u->steps(0), 5, u->bumps(0)},
              {"5.25inch", u->motor(1), second_disks_.current().has_value(), u->steps(1), 5, u->bumps(1)}};
    }
    return {{"5.25inch", ieee_.active(), disks_.current().has_value()}};
  }

  void rebind_tape() { deck_.rebind(tapes_.current_entry() ? &tapes_.current_entry()->value : nullptr); }

  void latch_transport(const InputFrame& input) {
    const auto first = controller_.buttons().size() - 2 - kTransport.size();
    for (std::size_t i = 0; i < kTransport.size(); ++i) {
      const bool down = input.pressed(first + i);
      if (down && !transport_held_[i]) {
        switch (i) {
        case 0:
          tape_key_ = tape_recording_ || (deck_.loaded() && deck_.elapsed() < deck_.length());
          break;
        case 1:
          tape_key_ = false;
          tape_recording_ = false;
          tape_motor_ = false;
          break;
        case 2:
          tape_recording_ = false;
          deck_.seek(0);
          break;
        case 3:
          tape_recording_ = false;
          if (deck_.block() + 1 < deck_.blocks().size())
            deck_.seek(deck_.block() + 1);
          break;
        case 4:
          tape_recording_ = false;
          if (deck_.block() > 0)
            deck_.seek(deck_.block() - 1);
          break;
        case 5:
          tape_pulses_.clear();
          tape_recording_ = true;
          tape_key_ = true;
          tape_record_level_ = cassette_write_level();
          tape_record_last_edge_ = cycles_;
          tape_recorded_edge_ = false;
          break;
        }
      }
      transport_held_[i] = down;
    }
  }

  void tape_tick() {
    const bool old_motor = tape_motor_;
    tape_motor_ = tape_key_ && (pia1_.b.control & 0x20) != 0 && !pia1_.cb2();
    if (tape_recording_) {
      if (tape_motor_ && !old_motor) {
        tape_record_level_ = cassette_write_level();
        tape_record_last_edge_ = cycles_;
        tape_recorded_edge_ = false;
      }
    } else if (tape_motor_ && !deck_.clock()) {
      tape_key_ = tape_motor_ = false;
    }
    tape_level_ = tape_recording_ || !tape_motor_ || deck_.level();
  }

  [[nodiscard]] bool cassette_write_level() const {
    return (static_cast<std::uint8_t>(via_.b.or_ | ~via_.b.ddr) & 0x08) != 0;
  }

  void record_tape_tick() {
    if (!tape_recording_ || !tape_motor_) {
      return;
    }
    const bool level = cassette_write_level();
    if (level == tape_record_level_) {
      return;
    }
    // A pulse runs from one rising edge to the next: the ROM starts each with the line going high (timed from the
    // falling edges, each pulse would take half of its neighbour's).
    if (level) {
      if (tape_recorded_edge_) {
        const std::int64_t length = cycles_ - tape_record_last_edge_;
        if (length > 0 && tape_pulses_.size() < kTapePulseCapacity) {
          tape_pulses_.push_back(static_cast<std::uint32_t>(std::min<std::int64_t>(length, 0xffffffff)));
        }
      }
      tape_record_last_edge_ = cycles_;
      tape_recorded_edge_ = true;
    }
    tape_record_level_ = level;
  }

  void quick_load() {
    if (!quick_load_pending_)
      return;
    // The ROM initializes the BASIC pointers while clearing RAM at power-on. Wait for its prompt.
    constexpr std::array<std::uint8_t, 6> ready{18, 5, 1, 4, 25, '.'};
    if (std::ranges::search(screen(), ready).empty())
      return;
    const auto* entry = programs_.current_entry();
    quick_load_pending_ = false;
    if (!entry)
      return;
    const auto& program = entry->value;
    std::ranges::copy(program.data, ram_.begin() + program.address);
    if (program.address == 0x0401) {
      const auto end = program.address + program.data.size();
      for (const auto pointer : {0x2a, 0x2c, 0x2e}) {
        ram_[pointer] = static_cast<std::uint8_t>(end);
        ram_[pointer + 1] = static_cast<std::uint8_t>(end >> 8);
      }
    }
  }

  void update_ieee() {
    const auto pb = static_cast<std::uint8_t>(via_.b.or_ | ~via_.b.ddr);
    const devices::Ieee488Lines own{(pb & 4) != 0, pia2_.cb2(), (pb & 2) != 0, pia2_.ca2(), pia1_.ca2(), data_out()};
    if (unit() != nullptr)
      unit()->tick(own);
    else
      ieee_.tick(own);
  }

  [[nodiscard]] std::uint8_t data_out() const { return static_cast<std::uint8_t>(pia2_.b.output | ~pia2_.b.direction); }

  // The disk units there are ROMs for: with none, or by choice, the quick one stands in.
  void make_units(const CoreCreateParams& params) {
    using Unit = devices::CbmDualDrive;
    if (config_.drive == "Quick") {
      return;
    }
    const auto rom = [&](const char* id) {
      return params.firmware ? params.firmware("pet." + std::string(id)) : std::nullopt;
    };
    const auto make = [&](Unit::Model model, const char* dos, const char* controller) {
      const auto a = rom(dos), b = rom(controller);
      if (!a || !b) {
        return std::unique_ptr<Unit>{};
      }
      return std::make_unique<Unit>(model, Unit::Roms{{a->begin(), a->end()}, {b->begin(), b->end()}}, 8);
    };
    units_[0] = make(Unit::Model::Cbm4040, "dos4040", "fdc4040");
    units_[1] = make(Unit::Model::Cbm8050, "dos8050_8250", "fdc8050");
    units_[2] = make(Unit::Model::Cbm8250, "dos8050_8250", "fdc8050");
    if (std::ranges::any_of(units_, [](const auto& unit) { return !unit; })) {
      units_ = {};
      return;
    }
    unit_ = config_.drive == "4040"   ? 0
            : config_.drive == "8050" ? 1
            : config_.drive == "8250" ? 2
            : config_.model.basic < 4 ? 0
                                      : 1;
  }

  [[nodiscard]] devices::CbmDualDrive* unit() const {
    return unit_ < 0 ? nullptr : units_[static_cast<std::size_t>(unit_)].get();
  }
  [[nodiscard]] const devices::Ieee488Lines& bus_lines() const {
    return unit() != nullptr ? unit()->lines() : ieee_.lines();
  }
  [[nodiscard]] static std::shared_ptr<devices::GcrDisk> tracks_of(MediaQueue<Disk>& disks) {
    return disks.current_entry() ? disks.current_entry()->value.tracks : nullptr;
  }

  // A disk goes into a drive, or comes out. "To suit the disk" plugs in the unit that reads it.
  void mount_disk(int drive) {
    if (unit() == nullptr) {
      ieee_.mount(disks_.current_entry() ? &disks_.current_entry()->value : nullptr);
      return;
    }
    const auto* chooser = disks_.current_entry() ? disks_.current_entry() : second_disks_.current_entry();
    if (config_.drive == "Automatic" && chooser != nullptr) {
      const auto& ext = chooser->value.ext;
      const int wanted = ext == "d64" ? 0 : ext == "d80" ? 1 : 2;
      if (wanted != unit_) {
        unit_ = wanted;
        unit()->rebind(0, tracks_of(disks_));
        unit()->rebind(1, tracks_of(second_disks_));
        unit()->power_on();
      }
    }
    unit()->insert(drive, tracks_of(drive == 0 ? disks_ : second_disks_));
  }
  void rebind_disks() {
    if (unit() != nullptr) {
      unit()->rebind(0, tracks_of(disks_));
      unit()->rebind(1, tracks_of(second_disks_));
    } else {
      ieee_.rebind(disks_.current_entry() ? &disks_.current_entry()->value : nullptr);
    }
  }
  [[nodiscard]] bool disk_active() const {
    return unit() != nullptr ? unit()->light(0) || unit()->light(1) : ieee_.active();
  }

  static void load_rom(const CoreCreateParams& params, const std::string& id, std::span<std::uint8_t> destination) {
    const auto bytes = params.firmware ? params.firmware("pet." + id) : std::nullopt;
    if (!bytes || bytes->size() != destination.size()) {
      throw std::runtime_error("Missing or wrong-sized PET firmware: pet." + id);
    }
    std::ranges::copy(*bytes, destination.begin());
  }

  void power_on() {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(expansion_, std::uint8_t{0});
    screen_.fill(0);
    std::ranges::fill(upper_, std::uint8_t{0});
    if (superpet_) {
      superpet_->ram.fill(0);
    }
    cpu_.power_on();
    crtc_.hard_reset();
    monitor_.reset();
    crtc_index_ = 0;
    discrete_clock_ = 0;
    shift_lock_ = false;
    reset_board();
    if (unit() != nullptr)
      unit()->power_on();
  }

  void reset_board() {
    cpu_.reset_now();
    pia1_.reset();
    pia2_.reset();
    pia1_.b.in_source = 0xff;
    pia1_.b.cx2_in_source = true;
    pia2_.b.cx2_in_source = true;
    via_.reset();
    bank_control_ = 0;
    if (superpet_) {
      superpet_->reset();
      cpu6809_.reset();
      running_6809_ = superpet_->runs_6809();
    }
    if (unit() != nullptr)
      unit()->reset();
    else
      ieee_.mount(disks_.current_entry() ? &disks_.current_entry()->value : nullptr);
    tape_motor_ = false;
    tape_level_ = true;
    interrupt_entry_ = false;
    synth_.clear();
    audio_level_ = 0;
  }

  static std::string control(std::string_view key) { return "Key " + std::string(key); }

  void latch_keys(const InputFrame& input) {
    keys_.fill(0);
    std::size_t index = 0;
    for (std::size_t row = 0; row < matrix_.size(); ++row) {
      for (std::size_t column = 0; column < matrix_[row].size(); ++column) {
        if (!matrix_[row][column].empty() && input.pressed(index++)) {
          keys_[row] |= static_cast<std::uint8_t>(1u << column);
        }
      }
    }
    const bool lock = input.pressed(index);
    if (lock && !shift_lock_held_)
      shift_lock_ = !shift_lock_;
    shift_lock_held_ = lock;
    if (shift_lock_)
      keys_[config_.business ? 6 : 8] |= 1;
  }

  // What the picture is made from: the 8296's in its main RAM, 8K of it within reach.
  [[nodiscard]] std::span<std::uint8_t> screen() {
    return (config_.model.pla ? std::span(upper_) : std::span(screen_))
        .first(static_cast<std::size_t>(config_.screen_bytes()));
  }

  // ---- the 8296's memory ----
  // The rules below give what its two logic arrays do, over all their inputs. Those are the bank register at &FFF0 (as
  // the 8096's), and three lines of the user port, high unless a program or something plugged in pulls them down.
  struct Lines {
    bool a, nine, on; // ROM at &A000, at &9000, and at all
  };
  [[nodiscard]] Lines rom_lines() const {
    const int pins = via_.a.or_ | (~via_.a.ddr & 0xff);
    return {(pins & 1) != 0, (pins & 2) != 0, (pins & 4) != 0};
  }
  [[nodiscard]] bool expansion_seen() const { return (bank_control_ & 0x80) != 0; }

  [[nodiscard]] bool io_8296(std::uint16_t address) const {
    if ((address >> 8) != 0xe8) {
      return false;
    }
    const auto lines = rom_lines();
    return (bank_control_ & 0x40) != 0 || (!expansion_seen() && (lines.on || lines.a));
  }

  // Whether a read finds ROM there (or its empty socket).
  [[nodiscard]] bool rom_8296(std::uint16_t address) const {
    if (address < 0x9000) {
      return false;
    }
    const bool editor = address >= 0xe000 && address < 0xf000;
    if (expansion_seen()) {
      return (bank_control_ & 0x40) != 0 && address >= 0xe800 && address < 0xf000;
    }
    const auto lines = rom_lines();
    if (address < 0xb000) {
      return lines.on && (address < 0xa000 ? lines.nine : lines.a);
    }
    return lines.on || (lines.a && (address >= 0xf000 || (editor && lines.nine)));
  }

  // The RAM at an address, whether or not a ROM hides it from a read.
  template <class Self>
  static auto ram_8296(Self& self, std::uint16_t address) -> decltype(self.ram_.data()) {
    if (address < 0x8000) {
      return &self.ram_[address];
    }
    if (!self.expansion_seen() || (address < 0x9000 && (self.bank_control_ & 0x20) != 0)) {
      return &self.upper_[address & 0x7fff];
    }
    return self.expansion_byte(address);
  }

  void write_8296(std::uint16_t address, std::uint8_t value) {
    if (io_8296(address)) {
      write_io(address, value);
      return;
    }
    const bool expansion = expansion_seen() && !(address < 0x9000 && (bank_control_ & 0x20) != 0);
    const int protect = address < 0xc000 ? 1 : 2;
    if (address < 0x8000 || !expansion || ((bank_control_ & protect) == 0 && !rom_8296(address))) {
      *ram_8296(*this, address) = value;
      if (ram_hook_)
        ram_hook_(address, true);
    }
    if (address == 0xfff0) {
      bank_control_ = value; // (and the RAM under it is written as well)
    }
  }

  template <class Self>
  static auto expansion_at(Self& self, std::uint16_t address) -> decltype(self.ram_.data()) {
    const auto bank = address < 0xc000 ? ((self.bank_control_ >> 2) & 1) : (2 + ((self.bank_control_ >> 3) & 1));
    return &self.expansion_[bank * 0x4000 + (address & 0x3fff)];
  }
  [[nodiscard]] const std::uint8_t* expansion_byte(std::uint16_t address) const { return expansion_at(*this, address); }
  [[nodiscard]] std::uint8_t* expansion_byte(std::uint16_t address) { return expansion_at(*this, address); }

  [[nodiscard]] bool is_io(std::uint16_t address) const {
    if (config_.model.pla) {
      return io_8296(address);
    }
    return address >= 0xe800 && address < 0xf000 && !expansion_mapped(address);
  }

  [[nodiscard]] bool expansion_mapped(std::uint16_t address) const {
    if (expansion_.empty() || address < 0x8000 || (bank_control_ & 0x80) == 0)
      return false;
    if (address < 0x8800 && (bank_control_ & 0x20) != 0)
      return false;
    return address < 0xe800 || address >= 0xf000 || (bank_control_ & 0x40) == 0;
  }

  template <class Self>
  static auto ram_pointer(Self& self, std::uint16_t address) -> decltype(self.ram_.data()) {
    if (self.config_.model.pla) {
      return self.io_8296(address) || self.rom_8296(address) ? nullptr : ram_8296(self, address);
    }
    if (self.superpet_ && self.superpet_->is_window(address)) {
      return &self.superpet_->ram[self.superpet_->window(address)];
    }
    if (address < self.ram_.size())
      return &self.ram_[address];
    if (self.expansion_mapped(address)) {
      return self.expansion_byte(address);
    }
    if (address >= 0x8000 && address < 0x8800)
      return &self.screen_[address & (self.config_.screen_bytes() - 1)];
    return nullptr;
  }

  [[nodiscard]] const std::uint8_t* ram_byte(std::uint16_t address) const { return ram_pointer(*this, address); }
  [[nodiscard]] std::uint8_t* ram_byte(std::uint16_t address) { return ram_pointer(*this, address); }

  [[nodiscard]] std::uint8_t crtc_data() const {
    return crtc_index_ >= 14 && crtc_index_ <= 17 ? crtc_.reg(crtc_index_) : 0;
  }

  [[nodiscard]] std::size_t key_row() const { return pia1_.a.out_sink & 15; }

  void pins(bool sync) {
    const auto row = key_row();
    pia1_.b.in_sink = row < keys_.size() ? static_cast<std::uint8_t>(~keys_[row]) : 0xff;
    const auto& bus = bus_lines();
    pia1_.a.in_sink = static_cast<std::uint8_t>((tape_key_ ? 0xef : 0xff) & (bus.eoi && pia1_.ca2() ? 0xff : 0xbf));
    // (the bus's receivers hear the computer's own drivers too: Commodore's diagnostics test the bus by it)
    if (superpet_ && superpet_->diagnostic())
      pia1_.a.in_sink &= 0x7f;
    pia2_.a.in_sink = static_cast<std::uint8_t>(bus.data & data_out());
    pia1_.set_cx1(pia1_.a, tape_level_, cycles_);
    pia1_.set_cx1(pia1_.b, sync, cycles_);
    pia2_.set_cx1(pia2_.a, (via_.b.p & 4) != 0, cycles_);
    pia2_.set_cx1(pia2_.b, true, cycles_);
    if (!sync)
      via_.b.p &= 0xdf;
    if (!bus.ndac || !pia2_.ca2())
      via_.b.p &= 0xfe;
    if (!bus.nrfd || (via_.b.ddr & ~via_.b.or_ & 2))
      via_.b.p &= 0xbf;
    if (!bus.dav || !pia2_.cb2())
      via_.b.p &= 0x7f;
  }

  // The SuperPET's cycles are those of whichever processor has the bus. An instruction of the 6809's may end past the
  // end of the frame, and the next frame is as much shorter.
  void run_superpet() {
    while (over_ < config_.frame_cycles()) {
      if (running_6809_) {
        cpu6809_.step();
        cpu6809_.firq = cpu6809_.in_sync() && superpet_->waiting_in_sync();
      } else {
        clock(over_, render_);
        ++over_;
      }
    }
    over_ -= config_.frame_cycles();
  }

  // The one that takes over starts from its reset.
  void choose_processor() {
    if (superpet_->runs_6809() == running_6809_) {
      return;
    }
    running_6809_ = !running_6809_;
    if (running_6809_) {
      cpu6809_.reset();
    } else {
      cpu_.reset_now();
    }
  }

  void clock(int time, bool render) {
    const auto beam = start_cycle();
    via_.phi2_leading();
    snow_write_ = false;
    const bool starting = cpu_.sync();
    const auto pc = cpu_.address();
    cpu_.decode();
    if (starting) {
      if (cpu_.interrupting()) {
        interrupt_entry_ = true;
      } else {
        if (exec_hook_ || step_hook_ || trace_sink_)
          trace(pc);
        interrupt_entry_ = false;
      }
    }
    cpu_.access();
    end_cycle(time, render, beam);
  }

  // What the machine does before a processor's access: the lines as they stand, and the video's sync, which it gives
  // back.
  struct Beam {
    int column, line;
    bool sync;
  };
  Beam start_cycle() {
    const int column = config_.model.crtc ? crtc_.c0() : discrete_clock_ % 64;
    const int line = config_.model.crtc ? crtc_.c4() * (crtc_.reg(9) + 1) + crtc_.ra() : discrete_clock_ / 64;
    const bool sync =
        config_.model.crtc ? crtc_.vsync() : discrete_clock_ >= 19 * 64 + 46 && discrete_clock_ < 219 * 64 + 46;
    tape_tick();
    update_ieee();
    pins(sync);
    if (pia1_.next_event() <= cycles_)
      pia1_.run_events(cycles_);
    if (pia2_.next_event() <= cycles_)
      pia2_.run_events(cycles_);
    const bool irq = pia1_.irqa() || pia1_.irqb() || pia2_.irqa() || pia2_.irqb() || via_.irq();
    cpu_.set_irq(irq);
    cpu6809_.irq = irq;
    via_.phi2_leading();
    snow_write_ = false;
    return {column, line, sync};
  }

  void end_cycle(int time, bool render, const Beam& beam) {
    pins(beam.sync);
    via_.phi2_trailing();
    record_tape_tick();
    const int level = (pia1_.a.out_sink & 0x80) && via_.b.c2 ? 2500 : 0;
    if (level != audio_level_) {
      synth_.add_delta(static_cast<std::uint32_t>(time), level - audio_level_, level - audio_level_);
      audio_level_ = level;
    }
    if (render || analog_)
      draw(beam.column, beam.line, render);
    if (config_.model.crtc) {
      crtc_.clock();
    } else if (++discrete_clock_ == config_.frame_cycles()) {
      discrete_clock_ = 0;
    }
    ++cycles_;
  }

  void draw(int column, int line, bool render) {
    const bool crtc = config_.model.crtc;
    const int x = (crtc ? column + 4 : column - 2) * config_.char_pixels();
    const int y = line + (crtc ? 16 : 21);
    const bool in_view = x >= 0 && x + config_.char_pixels() <= width_ && y >= 0 && y < kHeight;
    if (!analog_ && !in_view)
      return;
    const bool active = crtc ? crtc_.disptmg() : column >= 6 && column < 46 && line >= 20 && line < 220 && pia1_.ca2();
    const int address = crtc ? crtc_.vma() : (line - 20) / 8 * 40 + column - 6;
    const int raster = crtc ? crtc_.ra() : (line - 20) & 7;
    const bool upper_bank = (address & 0x2000) != 0;
    const bool invert_screen = crtc && (address & 0x1000) == 0;
    const int group = (upper_bank ? 0x800 : 0) + (via_.a.c2 ? 0x400 : 0);
    const int characters = config_.model.wide ? 2 : 1;
    const auto memory = screen();
    const bool hs = crtc ? crtc_.hsync() : column >= 52 && column < 57;
    const bool vs = crtc ? crtc_.vsync() : line >= 224 && line < 228;
    for (int c = 0; c < characters; ++c) {
      int pattern = 0;
      if (active) {
        const auto code = memory[static_cast<std::size_t>((address * characters + c) & (config_.screen_bytes() - 1))];
        if (raster < 8) {
          pattern = chars_[group + (code & 0x7f) * 8 + raster];
          if ((code & 0x80) != 0)
            pattern ^= 0xff;
        }
        if (invert_screen)
          pattern ^= 0xff;
        if (snow_write_)
          pattern = 0xff;
      }
      if (analog_) {
        const std::uint32_t light = ink_ == kGreen ? 0xffaaaaaa : 0xffc4ccdc;
        std::array<std::uint32_t, 8> dots;
        for (int dot = 0; dot < 8; ++dot) {
          dots[static_cast<std::size_t>(dot)] = (pattern & (0x80 >> dot)) != 0 ? light : kBlack;
        }
        monitor_.video_dots(dots.data(), 8, hs, vs, render);
      } else if (in_view && render) {
        for (int dot = 0; dot < 8; ++dot) {
          picture_[y * width_ + x + c * 8 + dot] = (pattern & (0x80 >> dot)) != 0 ? ink_ : kBlack;
        }
      }
    }
  }

  void trace(std::uint16_t pc) {
    if (trace_sink_) {
      if (interrupt_entry_)
        trace_sink_({"====IRQ====", {}});
      char registers[96];
      if (running_6809_) {
        std::snprintf(registers, sizeof registers, "A:%02X B:%02X X:%04X Y:%04X U:%04X S:%04X DP:%02X CC:%02X Cy:%llu",
                      cpu6809_.A, cpu6809_.B, cpu6809_.X, cpu6809_.Y, cpu6809_.U, cpu6809_.S, cpu6809_.DP, cpu6809_.CC,
                      static_cast<unsigned long long>(cycles_));
      } else {
        std::snprintf(registers, sizeof registers, "A:%02X X:%02X Y:%02X S:%02X P:%02X Cy:%llu", cpu_.A, cpu_.X, cpu_.Y,
                      cpu_.S, cpu_.P, static_cast<unsigned long long>(cycles_));
      }
      char at[8];
      std::snprintf(at, sizeof at, "$%04X", pc);
      trace_sink_({std::string(at) + "  " + disassemble(pc).text, registers});
    }
    if (exec_hook_)
      exec_hook_(pc);
    if (step_hook_)
      step_hook_({pc, running_6809_ ? cpu6809_.S : 0x100u + cpu_.S, interrupt_entry_});
  }

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    if (running_6809_) {
      const auto& c = cpu6809_;
      return {{"A", c.A, 8},  {"B", c.B, 8},   {"X", c.X, 16},  {"Y", c.Y, 16},  {"U", c.U, 16},
              {"S", c.S, 16}, {"DP", c.DP, 8}, {"CC", c.CC, 8}, {"PC", c.PC, 16}};
    }
    return {{"A", cpu_.A, 8}, {"X", cpu_.X, 8}, {"Y", cpu_.Y, 8},
            {"S", cpu_.S, 8}, {"P", cpu_.P, 8}, {"PC", cpu_.PC, 16}};
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    auto v = static_cast<std::uint8_t>(value);
    if (running_6809_) {
      const auto word = static_cast<std::uint16_t>(value);
      for (const auto& [id, at] :
           {std::pair{"A", &cpu6809_.A}, {"B", &cpu6809_.B}, {"DP", &cpu6809_.DP}, {"CC", &cpu6809_.CC}}) {
        if (name == id) {
          *at = v;
          return true;
        }
      }
      for (const auto& [id, at] : {std::pair{"X", &cpu6809_.X},
                                   {"Y", &cpu6809_.Y},
                                   {"U", &cpu6809_.U},
                                   {"S", &cpu6809_.S},
                                   {"PC", &cpu6809_.PC}}) {
        if (name == id) {
          *at = word;
          return true;
        }
      }
      return false;
    }
    if (name == "A")
      cpu_.A = v;
    else if (name == "X")
      cpu_.X = v;
    else if (name == "Y")
      cpu_.Y = v;
    else if (name == "S")
      cpu_.S = v;
    else if (name == "P")
      cpu_.P = v;
    else if (name == "PC") {
      const auto pc = static_cast<std::uint16_t>(value);
      cpu_.jump(pc, peek(pc));
    } else
      return false;
    return true;
  }

  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cycles_); }
  [[nodiscard]] std::string cpu_name() const override { return running_6809_ ? "6809" : "6502"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    if (running_6809_) {
      auto d =
          devices::disassemble_m6809(static_cast<std::uint16_t>(address), [this](std::uint16_t a) { return peek(a); });
      return {std::move(d.text), d.length};
    }
    auto d = devices::disassemble_m6502(
        static_cast<std::uint16_t>(address), [this](std::uint16_t a) { return peek(a); },
        devices::M6502Variant::Nmos6502);
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override { return "6502: PC, instruction, A, X, Y, S, P, cycles"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_sink_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_hook_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }

  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {config_.model.basic == 1 ? "pet" : "pet-travel"};
  }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    std::vector<KeyboardRow> result;
    for (std::string_view keys : config_.business ? kBusinessRows : kGraphicsRows) {
      KeyboardRow row;
      while (!keys.empty()) {
        const auto split = keys.find('|');
        const auto key = keys.substr(0, split);
        const bool shift = key == "Left Shift" || key == "Right Shift";
        const bool keypad = key.starts_with("KP ") ||
                            (!config_.business && key.size() == 1 &&
                             std::string_view("0123456789./*+=-").find(key.front()) != std::string_view::npos);
        const float width = key == "Space" ? 6.0f : key.empty() ? 0.5f : shift || key.size() > 8 ? 1.5f : 1.0f;
        row.keys.push_back({key.empty() ? "" : control(key),
                            std::string(keypad && config_.business ? key.substr(3) : key),
                            {},
                            width,
                            shift,
                            {},
                            shift,
                            keypad});
        keys.remove_prefix(split == std::string_view::npos ? keys.size() : split + 1);
      }
      result.push_back(std::move(row));
    }
    return result;
  }

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(PetCore& core) : core_(core) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 65536; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return core_.peek(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override {
      if (auto* dest = core_.ram_byte(static_cast<std::uint16_t>(a)))
        *dest = v;
    }

  private:
    PetCore& core_;
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    return std::span(domains_).first(config_.model.pla ? 5u : expansion_.empty() ? 3u : 4u);
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return &ram_domain_; }
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(this);
    default:
      return nullptr;
    }
  }

  Configuration config_;
  const std::array<Row, 10>& matrix_;
  int width_;
  std::vector<std::uint32_t> picture_;
  std::uint32_t ink_ = kGreen;  // the lit phosphor's colour
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> expansion_;
  std::array<std::uint8_t, 0x800> screen_{};
  std::vector<std::uint8_t> upper_; // the 8296's second 32K, whose start is its screen
  std::array<std::uint8_t, 0x1000> chars_{};
  std::array<std::uint8_t, 0x7000> rom_{};
  CpuLink link_{*this};
  devices::M6502<CpuLink> cpu_{link_, devices::M6502Variant::Nmos6502};
  std::unique_ptr<SuperPet> superpet_;
  Link6809 link6809_{*this};
  devices::M6809<Link6809> cpu6809_{link6809_};
  bool running_6809_ = false;
  bool render_ = true;
  int over_ = 0; // the cycle of the frame, which an instruction of the 6809's can run past the end of
  devices::Pia6821 pia1_, pia2_;
  devices::Via6522 via_;
  using Crtc = devices::Crtc6845<PetCore>;
  // The PET firmware lets HSYNC extend past the end of a scanline. Type 0 keeps the
  // board's display timing active across this overlap and supplies the sixteen-line VSYNC.
  Crtc crtc_{Crtc::Type::Type0, *this};
  devices::StereoSynth synth_;
  devices::CrtMonitor monitor_;
  bool analog_ = false;
  std::span<const std::int16_t> audio_;
  ControllerDefinition controller_{"Commodore PET"};
  FrameCounters counters_;
  std::array<std::uint8_t, 10> keys_{};
  bool polled_ = false, power_held_ = false, reset_held_ = false;
  bool shift_lock_ = false, shift_lock_held_ = false;
  bool snow_write_ = false, interrupt_entry_ = false;
  std::int64_t cycles_ = 0;
  Datasette deck_;
  bool tape_key_ = false, tape_motor_ = false, tape_level_ = true;
  std::vector<std::uint32_t> tape_pulses_;
  bool tape_recording_ = false, tape_record_level_ = true, tape_recorded_edge_ = false;
  std::int64_t tape_record_last_edge_ = 0;
  std::array<bool, kTransport.size()> transport_held_{};
  IeeeDrive ieee_;
  const std::array<MediaSlot, 4> slots_{{
      {"tape", "Tape", {"tap", "t64", "wav", "csw"}},
      {"drive_8", "IEEE-488 Drive 8", {"d64", "d80", "d82"}},
      {"program", "Quick Load", {"prg"}},
      {"drive_8b", "IEEE-488 Drive 8, unit 1", {"d64", "d80", "d82"}},
  }};
  MediaQueue<TapeImage> tapes_;
  MediaQueue<Disk> disks_;
  MediaQueue<Disk> second_disks_;
  std::array<std::unique_ptr<devices::CbmDualDrive>, 3> units_; // the 4040, 8050 and 8250
  std::int32_t unit_ = -1;                                      // which is plugged in (-1: the quick one)
  MediaQueue<Program> programs_;
  bool quick_load_pending_ = false;
  int discrete_clock_ = 0, audio_level_ = 0;
  std::uint8_t crtc_index_ = 0, bank_control_ = 0;
  ByteSpanDomain ram_domain_, screen_domain_, upper_domain_, expansion_domain_;
  BusDomain bus_domain_{*this};
  std::array<MemoryDomain*, 5> domains_{&bus_domain_, &ram_domain_, &screen_domain_, &expansion_domain_,
                                        &upper_domain_};
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
};

std::uint8_t CpuLink::read(std::uint16_t address) { return core.read(address); }
void CpuLink::write(std::uint16_t address, std::uint8_t value) { core.write(address, value); }
std::uint8_t Link6809::read(std::uint16_t address) { return core.read_6809(address); }
void Link6809::write(std::uint16_t address, std::uint8_t value) { core.write_6809(address, value); }
void Link6809::instruction_start(std::uint16_t pc) { core.start_6809(pc); }
void Link6809::interrupt_taken(std::uint16_t) { core.interrupt_6809(); }

class Factory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"2001", "PET 2001", "The first PET, with its chiclet keyboard and built-in cassette.", {{"model", s("2001")}}},
        {"2001n", "PET 2001-N", "The 2001 with a full keyboard and an external cassette.", {{"model", s("2001n")}}},
        {"3032", "CBM 3032", "The 3032 with BASIC 2.", {{"model", s("3032")}}},
        {"4032", "CBM 4032", "The 4032 with BASIC 4 and a 40-column screen.", {{"model", s("4032")}}},
        {"8032", "CBM 8032", "The 8032 with an 80-column screen.", {{"model", s("8032")}}},
        {"8096", "CBM 8096", "The 8096 with 96K.", {{"model", s("8096")}}},
        {"8296", "CBM 8296", "The last of the line, with 128K, in a low rounded case.", {{"model", s("8296")}}},
        {"superpet",
         "SuperPET",
         "An 8032 with a 6809 and the University of Waterloo's languages.",
         {{"model", s("superpet")}}},
        {"8296-execudesk",
         "CBM 8296 ExecuDesk",
         "The 8296 with its word processor and database in ROM.",
         {{"model", s("8296")}, {"roms", s("ExecuDesk")}}},
    };
  }

  Factory() {
    std::vector<SettingOption> models;
    for (const auto& model : kModels)
      models.push_back({model.id, model.label});
    sync_.add_enum("model", "Model", "The PET mainboard and built-in editor.", "2001", std::move(models));
    sync_.add_enum("ram", "Main RAM", "Main RAM on pre-CRTC models.", "auto",
                   {{"auto", "Model default"}, {"4", "4K"}, {"8", "8K"}, {"16", "16K"}, {"32", "32K"}});
    sync_.add_enum("video", "Video standard", "Vertical refresh and matching editor ROM.", "auto",
                   {{"auto", "Model default"}, {"50", "50 Hz"}, {"60", "60 Hz"}});
    sync_.add_enum("keyboard", "Keyboard", "Keyboard and editor on the 2001N, 3032 and 4032.", "auto",
                   {{"auto", "Model default"}, {"graphics", "Graphics"}, {"business", "Business"}});
    sync_.add_enum("drive", "Disk drive",
                   "Commodore's dual drives, each a computer of its own, or a quick stand-in that only loads and saves "
                   "programs. The "
                   "real ones need their ROMs; without them the quick one is used.",
                   "Automatic",
                   {{"Automatic", "To suit the disk"},
                    {"4040", "CBM 4040"},
                    {"8050", "CBM 8050"},
                    {"8250", "CBM 8250"},
                    {"Quick", "Quick"}});
    sync_
        .add_enum("processor", "Processor switch",
                  "The SuperPET's own switch. By program: the 6809 starts, with Waterloo's menu.", "Program",
                  {{"Program", "By program"}, {"6809", "6809"}, {"6502", "6502"}})
        .for_models({"superpet"});
    sync_
        .add_enum("window_ram", "Memory switch", "Whether the 64K behind &9000 can be written.", "On",
                  {{"On", "Read and write"}, {"Off", "Read only"}, {"Program", "By program"}})
        .for_models({"superpet"});
    sync_
        .add_enum("roms", "ROM sockets", "What the 8296 was sold with in its two spare sockets, and the editor for it.",
                  "None", {{"None", "Empty"}, {"ExecuDesk", "ExecuDesk: PaperClip and The Oracle"}})
        .for_models({"8296"});
    settings_.add_enum("display", "Display", "The raster drawn directly (white on the 2001, green on the later models), or an analog monitor with horizontal and vertical sync.",
                       "Clean", {{"Clean", "Raster"}, {"CRT", "CRT"}});
    sync_.add_bool("accelerate_loaders", "Accelerate tape loaders", "Shorten long pilot tones on standard ROM tapes.",
                   true);
    sync_.add_bool("snow", "Original PET video snow", "Display bus collisions on the PET 2001.", true);
    for (const auto& dump : kFirmware) {
      const std::string_view id = dump.id;
      const bool required = id == "basic1" || id == "edit1" || id == "kernal1" || id == "char1";
      firmware_.push_back({"pet." + std::string(id),
                           dump.file,
                           required,
                           {{dump.sha1, static_cast<std::uint64_t>(dump.size), dump.file}}});
    }
  }

  [[nodiscard]] const CoreInfo& info() const override { return info_; }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6502, 1 MHz", "discrete logic, 40 columns", "", "8K", "cassette, 5.25-inch disk"},
        {"2001n|3032", "", "", "", "32K", ""},
        {"4032", "", "Motorola 6845 CRTC, 40 columns", "beeper", "32K", ""},
        {"8032", "", "Motorola 6845 CRTC, 80 columns", "beeper", "32K", ""},
        {"8096", "", "Motorola 6845 CRTC, 80 columns", "beeper", "96K", ""},
        {"superpet", "MOS 6502 and Motorola 6809, 1 MHz", "Motorola 6845 CRTC, 80 columns", "beeper", "96K", ""},
        {"8296", "", "Motorola 6845 CRTC, 80 columns", "beeper", "128K", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_; }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_; }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override { return firmware_; }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override {
    return {"ram", "video", "keyboard", "snow", "roms", "processor", "window_ram"};
  }

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> map{
        {"Key !", "Left Alt+1"},
        {"Key $", "Left Alt+4"},
        {"Key %", "Left Alt+5"},
        {"Key &", "Left Alt+7"},
        {"Key (", "Left Alt+9"},
        {"Key )", "Left Alt+0"},
        {"Key #", "Left Alt+3"},
        {"Key '", "Left Alt+'"},
        {"Key ?", "Left Alt+/"},
        {"Key @", "Left Alt+2"},
        {"Key <", "Left Alt+,"},
        {"Key >", "Left Alt+."},
        {"Key Left Shift", "Left Shift"},
        {"Key Right Shift", "Right Shift"},
        {"Key Shift Lock", "CapsLock"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Home Clr", "Home"},
        {"Key Inst Del", "Backspace"},
        {"Key Cursor Right Left", "Right"},
        {"Key Cursor Down Up", "Down"},
        {"Key Run Stop", "End"},
        {"Key Rvs Off", "Left Ctrl"},
        {"Key Left Arrow", "Grave"},
        {"Key Up Arrow", "Delete"},
        {"Key Tab", "Tab"},
        {"Key Repeat", "Right Ctrl"},
        {"Key Esc", "Insert"},
        {"Key ,", ","},
        {"Key ;", ";"},
        {"Key [", "["},
        {"Key ]", "]"},
        {"Key \\", "Backslash"},
        {"Key *", "Keypad *"},
        {"Key +", "Keypad +"},
        {"Key -", "-, Keypad -"},
        {"Key /", "/, Keypad /"},
        {"Key .", "."},
        {"Key =", "="},
        {"Key \"", "'"},
        {"Key :", "NonUSBackslash"},
    };
    for (char letter = 'A'; letter <= 'Z'; ++letter)
      map["Key " + std::string(1, letter)] = std::string(1, letter);
    for (char digit = '0'; digit <= '9'; ++digit) {
      const std::string number(1, digit);
      map["Key " + number] = number;
      map["Key KP " + number] = "Keypad " + number;
    }
    map["Key KP ."] = "Keypad .";
    return map;
  }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<PetCore>(params);
  }

private:
  CoreInfo info_{
      "pet",
      "PET",
      "Commodore PET / CBM",
      "Commodore PET / CBM",
      "Vitrine contributors",
      "Commodore's PET 2001, 2001N, CBM 3032, 4032, 8032, 8096, 8296 and SuperPET with their built-in screens.",
      "Commodore",
      1977};
  SettingsSchema sync_, settings_;
  std::vector<FirmwareRequirement> firmware_;
};

} // namespace

const emu::CoreFactory& pet_factory() {
  static const Factory factory;
  return factory;
}

} // namespace vitrine::cores