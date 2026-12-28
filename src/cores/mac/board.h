// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/mac/keyboard.h"
#include "cores/mac/storage.h"
#include "devices/bus/nubus/nubus.h"
#include "devices/io/z8530/z8530.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/core.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::mac {

// The clock that the Macintoshes' chips count by, and the processor's in most: 15.6672 MHz.
inline constexpr int kBoardClock = 15667200;
inline constexpr int kBoardSccClock = 3672000;

struct CpuArchive {
  emu::StateArchive& archive;
  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

// What the Macintoshes with a 68020 or 68030 have in common: memory, a picture drawn a line at a time, sound,
// the keyboard's and the mouse's controls, the disks, the serial chip, and the debugger's side. `Machine` is the board
// itself, derived from this, and `Processor` its copy of Moira. The machine has:
//   void switch_on(); void restart();             // the Power and Reset buttons
//   void set_interrupt_button(bool down);
//   void take_input(const emu::InputFrame&);      // the keyboard's and mouse's
//   void run_instruction();
//   void draw_line(int row, std::span<std::uint32_t> pixels); void picture_ended(); void picture_started();
//   std::uint8_t peek(std::uint32_t address); std::uint8_t* ram_at(std::uint32_t address);  // tools' view of the bus
template <class Machine, class Processor>
class Board : public emu::Core,
              public emu::MemoryDomains,
              public emu::Debuggable,
              public emu::Disassembler,
              public emu::Tracer,
              public emu::ExecHooks,
              public emu::SaveRam {
public:
  Board(const emu::CoreCreateParams& params, std::size_t ram_size, std::vector<std::uint8_t> rom,
        const devices::NubusRaster& raster, const Storage::Fittings& fittings)
      : model_name_(params.sync_settings.get_string("model")),
        ram_(ram_size),
        rom_(std::move(rom)),
        raster_(raster),
        screen_(static_cast<std::size_t>(raster.width) * static_cast<std::size_t>(raster.height), kBlack),
        keyboard_(Keyboard::Model::kM0116, controller_, params),
        cpu_(static_cast<Machine&>(*this)),
        storage_(kBoardClock, fittings) {
    synth_.set_rates(kBoardClock, emu::kAudioSampleRate);
    schedule_line();
  }

  // The time, in the board's clocks, whatever the processor's.
  [[nodiscard]] std::uint64_t time() const {
    const auto clocks = static_cast<std::uint64_t>(cpu_.getClock());
    return clocks * board_part_ / cpu_part_;
  }

  // ---- Core ----

  emu::FrameResult run_frame(const emu::InputFrame& input, emu::RunFlags) override {
    if (input.pressed(power_)) {
      machine().switch_on();
    } else if (input.pressed(reset_)) {
      machine().restart();
    }
    machine().set_interrupt_button(input.pressed(interrupt_));
    keyboard_.update(input);
    machine().take_input(input);
    polled_ = false;
    const std::uint32_t field = fields_;
    while (field == fields_) {
      if (exec_) {
        exec_(cpu_.getPC());
      }
      if (step_) {
        step_({cpu_.getPC(), cpu_.getA(7), false});
      }
      if (trace_) {
        trace_line();
      }
      machine().run_instruction();
    }
    const std::uint64_t end = time();
    const std::uint64_t length = end - frame_start_;
    storage_.set_time(end);
    audio_.samples = synth_.end_frame(static_cast<std::uint32_t>(length));
    audio_ = storage_.end_frame(audio_, length);
    frame_start_ = end;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {!polled_, length};
  }

  const emu::ControllerDefinition& controller() const override { return controller_; }
  emu::VideoView video() const override {
    return {screen_.data(), raster_.width, raster_.height, raster_.width, raster_.width, raster_.height, 1};
  }
  emu::AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override {
    return {raster_.pixel_clock,
            static_cast<std::uint64_t>(raster_.line_pixels) * static_cast<std::uint64_t>(raster_.lines)};
  }
  emu::FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const emu::SettingsValues&) override {}
  std::string save_ram_name() const override { return "Macintosh-" + model_name_ + "-pram"; }

  // ---- debugging ----

  std::span<emu::MemoryDomain* const> domains() override { return domains_; }
  emu::MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return time(); }
  std::vector<emu::RegisterValue> registers() const override {
    std::vector<emu::RegisterValue> values;
    for (int i = 0; i < 8; ++i) {
      values.push_back({std::format("D{}", i), cpu_.getD(i), 32});
      values.push_back({std::format("A{}", i), cpu_.getA(i), 32});
    }
    values.push_back({"PC", cpu_.getPC(), 32});
    values.push_back({"SR", cpu_.getSR(), 16});
    values.push_back({"VBR", cpu_.getVBR(), 32});
    values.push_back({"CACR", cpu_.getCACR(), 32});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.jump(static_cast<std::uint32_t>(value));
      return true;
    }
    for (int i = 0; i < 8; ++i) {
      if (name == std::format("D{}", i)) {
        cpu_.setD(i, static_cast<std::uint32_t>(value));
        return true;
      }
      if (name == std::format("A{}", i)) {
        cpu_.setA(i, static_cast<std::uint32_t>(value));
        return true;
      }
    }
    return false;
  }
  emu::Disassembly disassemble(std::uint64_t address) const override {
    int length = 0;
    auto text = cpu_.disassemble("%i", static_cast<std::uint32_t>(address), &length);
    return {text, length};
  }
  std::string trace_header() const override { return "PC        Instruction    SR D0-D7 A0-A7"; }
  void set_trace_sink(std::function<void(const emu::TraceLine&)> sink) override { trace_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }

protected:
  static constexpr std::uint32_t kBlack = 0xff000000;
  static constexpr int kSampleClocks = 704; // a sound sample

  // A 25 MHz processor's clocks to the board's.
  static constexpr std::uint64_t kFastCpuPart = 15625;
  static constexpr std::uint64_t kFastBoardPart = 9792;
  void set_fast_processor() { set_processor_rate(kFastCpuPart, kFastBoardPart); }
  void set_processor_rate(std::uint64_t cpu_part, std::uint64_t board_part) {
    cpu_part_ = cpu_part;
    board_part_ = board_part;
  }
  // Holds the processor for so many of the board's clocks.
  void hold(int clocks) {
    const int cpu_part = static_cast<int>(cpu_part_);
    const int board_part = static_cast<int>(board_part_);
    cpu_.sync((clocks * cpu_part + board_part - 1) / board_part);
  }

  Machine& machine() { return static_cast<Machine&>(*this); }

  template <int kBytes>
  static std::uint32_t load(const std::uint8_t* from) {
    std::uint32_t value = 0;
    for (int i = 0; i < kBytes; ++i) {
      value = (value << 8) | from[i];
    }
    return value;
  }

  // The SCSI chip holds the processor until it has or wants a byte. False if that takes too long, a bus error.
  bool wait_for_scsi() {
    constexpr int kStep = 8;
    constexpr int kLongest = kBoardClock / 4;
    for (int waited = 0; !storage_.scsi().data_request(); waited += kStep) {
      if (waited > kLongest) {
        return false;
      }
      hold(kStep);
      storage_.scsi().advance(time());
    }
    return true;
  }

  std::uint8_t scc_read(std::uint32_t address) {
    return (address & 4) != 0 ? scc_.read_data(scc_channel(address), time())
                              : scc_.read_control(scc_channel(address), time());
  }
  void scc_write(std::uint32_t address, std::uint8_t value) {
    if ((address & 4) != 0) {
      scc_.write_data(scc_channel(address), value, time());
    } else {
      scc_.write_control(scc_channel(address), value, time());
    }
  }

  // A program's own accesses to its data, for the tools that watch them.
  void note_ram_access(std::uint32_t address, bool write) {
    if (ram_hook_ && (cpu_.getFC() & 3) == 1) {
      ram_hook_(address, write);
    }
  }

  // ---- the picture ----

  // A line's length in the processor's clocks has a fraction, which is carried on.
  void schedule_line() {
    const std::uint64_t part =
        line_fraction_ + static_cast<std::uint64_t>(raster_.line_pixels) * static_cast<std::uint64_t>(kBoardClock);
    raster_time_ = line_start_ + part / raster_.pixel_clock;
    line_fraction_ = part % raster_.pixel_clock;
  }
  void next_line() {
    if (line_ < raster_.height) {
      const auto width = static_cast<std::size_t>(raster_.width);
      machine().draw_line(line_, std::span(screen_).subspan(static_cast<std::size_t>(line_) * width, width));
    }
    line_start_ = raster_time_;
    ++line_;
    if (line_ == raster_.height) {
      ++fields_;
      machine().picture_ended();
    } else if (line_ == raster_.lines) {
      line_ = 0;
      machine().picture_started();
    }
    schedule_line();
  }
  [[nodiscard]] devices::NubusBeam beam() const {
    const std::uint64_t now = time();
    const std::uint64_t into = now > line_start_ ? now - line_start_ : 0;
    return {line_, static_cast<int>(into * raster_.pixel_clock / kBoardClock)};
  }

  void set_sound_level(std::uint64_t now, int left, int right) {
    const auto offset = static_cast<std::uint32_t>(now > frame_start_ ? now - frame_start_ : 0);
    synth_.add_delta(offset, left - sound_left_, right - sound_right_);
    sound_left_ = left;
    sound_right_ = right;
  }

  void sync_board(emu::StateArchive& archive) {
    CpuArchive adapter{archive};
    cpu_.serialize(adapter);
    archive.sync("Frame", counters_.frame);
    archive.sync("Lag", counters_.lag_count);
    archive.sync("IsLag", counters_.is_lag);
    archive.sync_array("RAM", std::span(ram_));
    archive.sync_array("Screen", std::span(screen_));
    archive.sync("Fields", fields_);
    archive.sync("Line", line_);
    archive.sync("LineStart", line_start_);
    archive.sync("LineFraction", line_fraction_);
    archive.sync("RasterTime", raster_time_);
    archive.sync("FrameStart", frame_start_);
    archive.sync("SoundLeft", sound_left_);
    archive.sync("SoundRight", sound_right_);
    scc_.sync_state(archive);
    synth_.sync_state(archive);
    storage_.sync_state(archive);
  }

private:
  static int scc_channel(std::uint32_t address) {
    return (address & 2) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
  }
  void trace_line() const {
    std::string values = std::format("SR={:04X} D=", cpu_.getSR());
    for (int i = 0; i < 8; ++i) {
      values += std::format("{:08X} ", cpu_.getD(i));
    }
    values += "A=";
    for (int i = 0; i < 8; ++i) {
      values += std::format("{:08X} ", cpu_.getA(i));
    }
    trace_({std::format("{:08X}  {}", cpu_.getPC(), disassemble(cpu_.getPC()).text), values});
  }

  void* query_service(emu::ServiceId id) override {
    using emu::ServiceId;
    switch (id) {
    case ServiceId::OnScreenKeyboard: return static_cast<emu::OnScreenKeyboard*>(&keyboard_);
    case ServiceId::MediaBay: return static_cast<emu::MediaBay*>(&storage_);
    case ServiceId::DriveActivity: return static_cast<emu::DriveActivity*>(&storage_);
    case ServiceId::DriveLight: return static_cast<emu::DriveLight*>(&storage_);
    case ServiceId::SaveRam: return static_cast<emu::SaveRam*>(this);
    case ServiceId::MemoryDomains: return static_cast<emu::MemoryDomains*>(this);
    case ServiceId::Debuggable: return static_cast<emu::Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<emu::Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<emu::Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<emu::ExecHooks*>(this);
    default: return nullptr;
    }
  }

  class BusDomain final : public emu::MemoryDomain {
  public:
    explicit BusDomain(Board& board) : board_(board) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return std::uint64_t{1} << 32; }
    int word_size() const override { return 4; }
    std::uint8_t peek(std::uint64_t address) const override {
      const auto place = mapped(static_cast<std::uint32_t>(address));
      return place ? board_.machine().peek(*place) : std::uint8_t{0xff};
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      const auto at = mapped(static_cast<std::uint32_t>(address));
      if (std::uint8_t* place = at ? board_.machine().ram_at(*at) : nullptr; place != nullptr) {
        *place = value;
      }
    }

  private:
    [[nodiscard]] std::optional<std::uint32_t> mapped(std::uint32_t address) const {
      if constexpr (requires { board_.machine().mapped(address); }) {
        return board_.machine().mapped(address);
      } else {
        return address;
      }
    }

    Board& board_;
  };

protected:
  std::string model_name_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  devices::NubusRaster raster_;
  std::vector<std::uint32_t> screen_;
  emu::ControllerDefinition controller_{"Macintosh"};
  Keyboard keyboard_;
  std::size_t mouse_left_ = controller_.add_button("Mouse Left", "Mouse");
  std::size_t mouse_x_ = controller_.add_axis("Mouse X", {-127, 127, 0}, "Mouse");
  std::size_t mouse_y_ = controller_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse");
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t interrupt_ = controller_.add_button("Interrupt", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");

  Processor cpu_;
  Storage storage_;
  devices::Z8530 scc_{{kBoardClock, 1, kBoardSccClock, kBoardSccClock}};
  devices::StereoSynth synth_;
  bool polled_ = false;
  std::uint64_t cpu_part_ = 1; // the processor's clock over the board's
  std::uint64_t board_part_ = 1;

  std::uint32_t fields_ = 0;
  int line_ = 0; // from the picture's first
  std::uint64_t line_start_ = 0;
  std::uint64_t line_fraction_ = 0;
  std::uint64_t raster_time_ = 0;
  std::uint64_t frame_start_ = 0;
  int sound_left_ = 0;
  int sound_right_ = 0;

private:
  emu::AudioView audio_{};
  emu::FrameCounters counters_{};
  BusDomain bus_{*this};
  emu::ByteSpanDomain ram_domain_{"RAM", ram_};
  emu::ByteSpanDomain rom_domain_{"ROM", rom_, false};
  std::array<emu::MemoryDomain*, 3> domains_{&bus_, &ram_domain_, &rom_domain_};
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  std::function<void(const emu::TraceLine&)> trace_;
};

} // namespace vitrine::cores::mac
