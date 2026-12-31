// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Olimex's Neo6502 of 2023: a WDC 65C02 at 6.25 MHz and an RP2040, which is all the rest. It holds the 65C02's memory
// and does what the program asks at FF00 (board.h), the picture on DVI, the sound and the USB keyboard among it.
//
//   0000-FEFF  RAM      0800  BASIC, put there as the board starts
//   FF00-FF0F  RAM that the RP2040 looks at: a write to FF00 is a command, done before the next instruction
//   FC00-FFFF  RAM too, with the kernel
//
// Time is in the 65C02's cycles. See docs/neo6502.md.

#include "cores/neo6502/neo6502.h"

#include "common/least.h"
#include "cores/neo6502/board.h"
#include "cores/neo6502/keyboard.h"
#include "cores/neo6502/programs.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/image_file_slot.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/sound/dac/dac8.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using neo6502::Board;
using neo6502::Input;

constexpr int kClockHz = 6'250'000;
constexpr int kFrameCycles = 104'167; // 60 Hz
constexpr int kLines = 525;           // VGA's, two for each of the picture's
constexpr int kSyncCycles = 0x10000;  // between the RP2040's looks at its USB devices
constexpr int kTickCycles = kClockHz / 50;
// The sound's samples are 12800/63 cycles apart.
constexpr int kSampleCycles = 12'800;
constexpr int kSampleParts = 63;

constexpr const char* kKernel = "neo6502.kernel";
constexpr const char* kBasic = "neo6502.basic";
constexpr const char* kKernelSha1 = "3626411a1ab28a59f51bdf8b5f5a6a3c4cc144a5";
constexpr const char* kBasicSha1 = "29479f35595d0995a7ec29435a5a1572b64f5bf1";
constexpr std::size_t kKernelSize = 1024;
constexpr std::size_t kBasicSize = 16'790;

constexpr std::array<const char*, 8> kPadControls = {"Left", "Right", "Up", "Down", "A", "B", "X", "Y"};

class Neo6502;

struct Link {
  Neo6502& machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

std::vector<std::uint8_t> firmware_file(const CoreCreateParams& params, const char* id) {
  auto image = params.firmware ? params.firmware(id) : std::nullopt;
  if (!image) {
    throw std::runtime_error(std::string("The Neo6502 needs its firmware (") + id + "): see the firmware manager.");
  }
  return std::move(*image);
}

class Neo6502 final : public MachineBase, private DriveLight {
  friend struct Link;

public:
  explicit Neo6502(const CoreCreateParams& params)
      : MachineBase("Neo6502", kClockHz, kFrameCycles),
        board_(firmware_file(params, kKernel), firmware_file(params, kBasic)),
        cpu_(link_, devices::M6502Variant::Wdc65C02), keyboard_(controller_),
        stick_({"usb", "USB stick", {"img", "neo", "bas"}},
               [this](std::shared_ptr<devices::DiskImage> stick, bool restored) {
                 board_.files().insert(std::move(stick), restored);
                 if (!restored && running_) {
                   power_on(); // the firmware looks for one only as it starts
                 }
               }),
        debug_(
            cpu_, [this](std::uint16_t address) { return ram()[address]; }, devices::M6502Variant::Wdc65C02),
        bus_([this](std::uint16_t address) { return ram()[address]; },
             [this](std::uint16_t address, std::uint8_t value) { write(address, value); }) {
    Input& input = board_.input();
    input.pads().count = static_cast<int>(params.sync_settings.get_int("gamepads"));
    input.mouse().present = params.sync_settings.get_bool("mouse");
    for (int pad = 0; pad < input.pads().count; ++pad) {
      const std::string player = "P" + std::to_string(pad + 1) + " ";
      for (std::size_t i = 0; i < kPadControls.size(); ++i) {
        pads_[static_cast<std::size_t>(pad)][i] = controller_.add_button(player + kPadControls[i], "Gamepads");
      }
    }
    if (input.mouse().present) {
      mouse_axes_ = {controller_.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse"),
                     controller_.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse")};
      mouse_buttons_ = {controller_.add_button("P1 Mouse Left", "Mouse"),
                        controller_.add_button("P1 Mouse Right", "Mouse"),
                        controller_.add_button("P1 Mouse Middle", "Mouse")};
    }
    stick_.make_cards({neo6502::is_stick_image, neo6502::stick_with,
                       "This is neither a USB stick's image nor a program for the Neo6502 (.neo or .bas)."});
    bay_.attach(stick_);
    add_power_buttons();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(object_domain_);
    add_domain(picture_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(keyboard_);
    offer<DriveLight>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
    running_ = true;
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    light_ = board_.files().take_activity();
    sample(input);
    board_.display().latch_pointer();
    next_line_ = 0;
    line_ = 0;
    if (board_.take_restart()) {
      power_on();
    }
    while (frame_cycle_ < kFrameCycles) {
      const int until = least(next_event_, next_line_, kFrameCycles);
      if (stall_ > 0 || board_.listening()) {
        const int held = std::max(until - frame_cycle_, 1);
        stall_ = std::max(stall_ - held, 0);
        advance_clock(held);
      } else {
        while (frame_cycle_ < until && stall_ == 0) {
          debug_.tick();
          advance_clock(1);
        }
      }
      if (frame_cycle_ >= next_line_) {
        show_line();
      }
      if (frame_cycle_ >= next_event_) {
        events();
      }
    }
    next_event_ -= kFrameCycles;
    next_sample_ -= kFrameCycles;
    next_tick_ -= kFrameCycles;
    next_sync_ -= kFrameCycles;
    ++frames_;
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), neo6502::kWidth, neo6502::kHeight, neo6502::kWidth, 640, 480};
  }

  void put_settings(const SettingsValues& settings) override {
    dac_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("neo6502", 1, [&] {
      stick_.sync_state(archive);
      cpu_.sync_state(archive);
      board_.sync_state(archive);
      dac_.sync_state(archive);
      archive.sync("frames", frames_);
      archive.sync("stall", stall_);
      archive.sync("next_event", next_event_);
      archive.sync("next_sample", next_sample_);
      archive.sync("sample_part", sample_part_);
      archive.sync("next_tick", next_tick_);
      archive.sync("next_sync", next_sync_);
    });
    if (archive.is_reading()) {
      for (int y = 0; y < neo6502::kHeight; ++y) {
        board_.display().show_line(y, row(y));
      }
    }
  }

private:
  [[nodiscard]] std::span<std::uint8_t, 0x10000> ram() { return board_.memory().ram; }
  [[nodiscard]] std::span<std::uint32_t, neo6502::kWidth> row(int y) {
    return std::span(pixels_).subspan(static_cast<std::size_t>(y * neo6502::kWidth)).first<neo6502::kWidth>();
  }

  // ---- power and reset: the button restarts the RP2040, which clears the memory ----
  void power_on() override {
    board_.start();
    cpu_.power_on();
    frames_ = 0;
    start_ = clock_;
    stall_ = 0;
    wait();
  }
  void reset_line() override { power_on(); }

  // ---- time ----
  [[nodiscard]] std::uint32_t centiseconds() const {
    // The firmware reckons a hundredth of a second as 10.24 * 1000 * 2048 / 2100 microseconds, in 32 bits.
    const auto milliseconds = static_cast<std::uint32_t>((clock_ - start_) * 4 / 25 >> 10);
    return milliseconds * 210 >> 11;
  }
  void wait() {
    constexpr int kCyclesPer4 = 25; // microseconds
    stall_ += static_cast<int>(board_.take_wait() * static_cast<std::uint64_t>(kCyclesPer4) / 4);
  }

  void show_line() {
    if (line_ < neo6502::kHeight) {
      board_.display().show_line(line_, row(line_));
    }
    ++line_;
    next_line_ = line_ < neo6502::kHeight ? line_ * 2 * kFrameCycles / kLines : kFrameCycles + 1;
  }

  void events() {
    if (frame_cycle_ >= next_sample_) {
      sample_part_ += kSampleCycles;
      next_sample_ += sample_part_ / kSampleParts;
      sample_part_ %= kSampleParts;
      dac_.set_both(synth_, sound_time(), static_cast<std::uint8_t>(board_.sound().next_sample() + 0x80));
    }
    if (frame_cycle_ >= next_tick_) {
      next_tick_ += kTickCycles;
      board_.sound().tick();
    }
    if (frame_cycle_ >= next_sync_) {
      next_sync_ += kSyncCycles;
      board_.input().repeat(centiseconds());
    }
    next_event_ = least(next_sample_, next_tick_, next_sync_);
  }

  // ---- the 65C02's memory ----
  void write(std::uint16_t address, std::uint8_t value) {
    ram()[address] = value;
    if (address == neo6502::kControlPort) {
      polled_ = polled_ || asks_for_input(value, ram()[neo6502::kControlPort + 1]);
      board_.command({centiseconds(), frames_});
      wait();
    }
  }
  [[nodiscard]] static bool asks_for_input(int group, int function) {
    return (group == 1 && function == 2) || (group == 2 && function >= 1 && function <= 3) || group == 7 ||
           (group == 11 && function == 3);
  }

  // ---- input ----
  void sample(const InputFrame& input) {
    Input& devices = board_.input();
    const neo6502::Keyboard::Report keys = keyboard_.read(input);
    if (devices.report(keys.modifiers, std::span(keys.keys).first(keys.count), centiseconds())) {
      power_on();
    }
    for (int pad = 0; pad < devices.pads().count; ++pad) {
      unsigned held = 0;
      for (std::size_t i = 0; i < kPadControls.size(); ++i) {
        held |= input.pressed(pads_[static_cast<std::size_t>(pad)][i]) ? 1u << i : 0u;
      }
      devices.pads().buttons[static_cast<std::size_t>(pad)] = static_cast<std::uint8_t>(held);
    }
    if (devices.mouse().present) {
      devices.move_mouse(input.axis(mouse_axes_[0]), input.axis(mouse_axes_[1]));
      unsigned held = 0;
      for (std::size_t i = 0; i < mouse_buttons_.size(); ++i) {
        held |= input.pressed(mouse_buttons_[i]) ? 1u << i : 0u;
      }
      devices.mouse().buttons = static_cast<std::uint8_t>(held);
    }
  }

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return light_; }
  [[nodiscard]] std::string light_label() const override { return "USB stick"; }

  Board board_;
  Link link_{*this};
  Cpu cpu_;
  neo6502::Keyboard keyboard_;
  ImageFileSlot stick_;
  SlotBay bay_;
  std::array<std::array<std::size_t, kPadControls.size()>, Input::kPads> pads_{};
  std::array<std::size_t, 2> mouse_axes_{};
  std::array<std::size_t, 3> mouse_buttons_{};
  devices::Dac8 dac_{"pwm"};

  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(std::size_t{neo6502::kWidth} * neo6502::kHeight);
  std::uint32_t frames_ = 0; // since the board started
  std::int64_t start_ = 0;   // when that was
  int stall_ = 0;            // cycles that the 65C02 waits for the RP2040
  int line_ = 0;
  int next_line_ = 0; // in the frame, as the rest
  int next_event_ = 0;
  int next_sample_ = 0;
  int sample_part_ = 0;
  int next_tick_ = kTickCycles;
  int next_sync_ = kSyncCycles;
  bool light_ = false;
  bool running_ = false;

  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", board_.memory().ram};
  ByteSpanDomain object_domain_{"Graphics RAM", board_.memory().objects};
  ByteSpanDomain picture_domain_{"Picture", board_.memory().picture};
};

std::uint8_t Link::read(std::uint16_t address) {
  machine.debug_.ram_access(address, false);
  return machine.ram()[address];
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine.debug_.ram_access(address, true);
  machine.write(address, value);
}

class Neo6502Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "neo6502",
        "",
        "Neo6502",
        "Neo6502",
        "Paul Robson and others (MIT) and Vitrine contributors",
        "A small open board with a real 65C02 and an RP2040 that does the rest: BASIC, sprites, "
        "tiles, a turtle, four sound channels and files on a USB stick.",
        "Olimex",
        2023};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "WDC W65C02S, 6.25 MHz", "RP2040: 320 by 240, 128 sprites", "RP2040: 4 channels", "64K, 32K for graphics",
         "USB stick"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_int("gamepads", "Gamepads", "How many USB gamepads are plugged in. Many games play by the keys too.",
                     1, 0, Input::kPads);
      schema.add_bool("mouse", "Mouse", "A USB mouse is plugged in.", true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The board's four channels.", 60, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kKernel, "Neo6502 kernel", true, {{kKernelSha1, kKernelSize, "firmware 1.3.0"}}},
        {kBasic, "NeoBASIC", true, {{kBasicSha1, kBasicSize, "firmware 1.3.0"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = neo6502::Keyboard::bindings();
    for (const char* player : {"1", "2"}) {
      const std::string control = std::string("P") + player + " ";
      const std::string pad = std::string("Pad") + player + " ";
      for (const char* name : kPadControls) {
        const bool way = std::string_view(name).size() > 1;
        bindings[control + name] = pad + name + (way ? ", " + pad + "LStick" + name : "");
      }
    }
    for (const char* button : {"Left", "Right", "Middle"}) {
      bindings[std::string("P1 Mouse ") + button] = std::string("Mouse ") + button;
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Neo6502>(params);
  }
};

} // namespace

const emu::CoreFactory& neo6502_factory() {
  static const Neo6502Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
