// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/core.h"
#include "emu/services.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// What every small machine's core has: the controller with its Reset and Power buttons, the frame and lag counters,
// the sound, the memory domains and the list of services. The machine derives from it and, each frame, calls
// begin_frame(), runs its CPU to the frame's end and returns end_frame().
class MachineBase : public emu::Core, private emu::MemoryDomains {
public:
  [[nodiscard]] const emu::ControllerDefinition& controller() const override { return controller_; }
  [[nodiscard]] emu::AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(clock_hz_), static_cast<std::uint64_t>(frame_cycles_)};
  }
  [[nodiscard]] emu::FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

protected:
  MachineBase(const std::string& name, int clock_hz, int frame_cycles)
      : clock_hz_(clock_hz), frame_cycles_(frame_cycles), controller_(name) {
    synth_.set_rates(clock_hz, emu::kAudioSampleRate);
    offer<emu::MemoryDomains>(*this);
  }

  // Power on: every memory in its state when cold, then what the reset line does.
  virtual void power_on() = 0;
  virtual void reset_line() = 0;

  // Call it once the machine's own buttons are in.
  void add_power_buttons() {
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");
  }

  void begin_frame(const emu::InputFrame& input) {
    const bool power = input.pressed(power_button_);
    const bool reset = input.pressed(reset_button_);
    if (power && !power_held_) {
      power_on();
    } else if (reset && !reset_held_) {
      reset_line();
    }
    power_held_ = power;
    reset_held_ = reset;
    polled_ = false;
  }

  emu::FrameResult end_frame(emu::RunFlags flags) { return end_frame(flags, frame_cycles_); }
  // The same after `cycles`, for a machine whose picture's sync ends its frames.
  emu::FrameResult end_frame(emu::RunFlags flags, int cycles) {
    frame_cycle_ -= cycles;
    const auto samples = synth_.end_frame(static_cast<std::uint32_t>(cycles));
    audio_ = flags.render_audio ? samples : std::span<const std::int16_t>{};
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
  }

  void advance_clock(int cycles) {
    clock_ += cycles;
    frame_cycle_ += cycles;
  }
  // Where in the frame a sound changes.
  [[nodiscard]] std::uint32_t sound_time() const {
    return static_cast<std::uint32_t>(std::clamp(frame_cycle_, 0, frame_cycles_ - 1));
  }

  template <class Service>
  void offer(Service& service) {
    services_.push_back({Service::kId, static_cast<void*>(&service)});
  }
  // The services of a Z80Debug or I8080Debug.
  template <class Debug>
  void offer_debugger(Debug& debug) {
    offer<emu::Debuggable>(debug);
    offer<emu::Disassembler>(debug);
    offer<emu::Tracer>(debug);
    offer<emu::ExecHooks>(debug);
  }
  // The first domain added is the main memory.
  void add_domain(emu::MemoryDomain& domain) { domain_list_.push_back(&domain); }

  void sync_base(emu::StateArchive& archive) {
    archive.section("machine", 1, [&] {
      archive.sync("clock", clock_);
      archive.sync("frame_cycle", frame_cycle_);
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("reset_held", reset_held_);
      archive.sync("power_held", power_held_);
      synth_.sync_state(archive);
    });
  }

  const int clock_hz_;
  const int frame_cycles_;
  std::int64_t clock_ = 0; // since the start
  int frame_cycle_ = 0;    // since the frame's
  bool polled_ = false;    // the machine looked at its input this frame
  bool reset_held_ = false;
  emu::ControllerDefinition controller_;
  devices::StereoSynth synth_;

private:
  [[nodiscard]] void* query_service(emu::ServiceId id) override {
    for (const auto& [offered, service] : services_) {
      if (offered == id) {
        return service;
      }
    }
    return nullptr;
  }
  std::span<emu::MemoryDomain* const> domains() override { return domain_list_; }
  emu::MemoryDomain* main_memory() override { return domain_list_.empty() ? nullptr : domain_list_.front(); }

  std::vector<std::pair<emu::ServiceId, void*>> services_;
  std::vector<emu::MemoryDomain*> domain_list_;
  emu::FrameCounters counters_{};
  std::span<const std::int16_t> audio_;
  std::size_t reset_button_ = 0;
  std::size_t power_button_ = 0;
  bool power_held_ = false;
};

} // namespace vitrine::cores
