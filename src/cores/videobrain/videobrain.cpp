// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VideoBrain Family Computer, of the VideoBrain Computer Company in Sunnyvale, California: an F8 with its own video
// chips, sold through department stores from the end of 1977.
//
//   &0000  ROM, 2K, on the CPU's side of the bus
//   &0800  the video chip's registers, 256 bytes
//   &0900  the expansion socket
//   &0C00  RAM, 1K
//   &1000  the cartridge, 4K
//   &2000  ROM, 2K; then the registers and the RAM again
//   &3000  the cartridge, 4K more
//
// Everything but the first 2K is on the video chip's side of a buffer. The CPU gets there only between the picture's
// own reads, and waits for its turn.
//
// The wiring is documented by MAME's driver (src/mame/vidbrain/vidbrain.cpp, BSD-3-Clause, Curt Coder). See
// docs/videobrain.md.

#include "cores/videobrain/videobrain.h"

#include "common/least.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/f8_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/videobrain/cartridge.h"
#include "cores/videobrain/controls.h"
#include "cores/videobrain/expander1.h"
#include "devices/cpu/f8/f8.h"
#include "devices/io/f3853/f3853.h"
#include "devices/video/uv201/uv201.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

class VideoBrain;
struct Link {
  VideoBrain* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  std::uint16_t interrupt_vector();
  void instruction_start(std::uint16_t pc, bool interrupt);
};
struct VideoHost {
  VideoBrain* machine_;
  std::uint8_t video_read(std::uint16_t address);
  void video_interrupt();
  void horizontal_blank(bool on);
};
using Cpu = devices::F8<Link>;
using Video = devices::Uv201<VideoHost>;

// The machine's clock is the colour clock, a quarter of 14.318181 MHz. The CPU has its own crystal, halved to 2 MHz:
// 715909 of the one to 400000 of the other.
constexpr int kClockHz = 3'579'545;
constexpr std::int64_t kColourRatio = 715'909;
constexpr std::int64_t kCpuRatio = 400'000;

// A frame here is one field, half of the chip's 525 lines. It starts in the vertical blank, ten lines into either.
constexpr int kFrameClocks = Video::kLineDots * Video::kFrameLines / 2;
constexpr int kFirstLine = Video::kOddLines + 252;
constexpr int kVirtualWidth = 323; // 189 dots of the 228 fill the tube's width, with lines of 4:3

constexpr std::uint16_t kAddressMask = 0x3FFF;
constexpr std::size_t kRomSize = 0x800;
constexpr std::uint16_t kRegisters = 0x0800;
constexpr std::uint16_t kExpansion = 0x0900;
constexpr std::uint16_t kRam = 0x0C00;
constexpr std::size_t kRamSize = 0x400;
constexpr std::uint16_t kCartridge = 0x1000;
constexpr std::uint16_t kSecondHalf = 0x2000;
constexpr std::uint16_t kCartridgeAgain = 0x3000;

// Port 1.
constexpr std::uint8_t kSoundClock = 0x10;
constexpr int kAccessoryShift = 5; // the ACCESSORY socket's two lines are bits 5 and 6
constexpr std::uint8_t kJoysticksOff = 0x80;
constexpr std::uint8_t kLatched = 0xF0; // the bits that read what was written

// The joysticks' timer, a 555 with 0.003 uF: the sum over time of the current through the selected potentiometers until
// it runs out, in cycles to the ohm times 2^40. C ln 3 is 3.2958e-9, at 3.579545 MHz.
constexpr std::int64_t kChargeUnit = std::int64_t{1} << 40;
constexpr std::int64_t kFullCharge = 12'971'594'394;

class VideoBrain final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;
  friend struct VideoHost;

public:
  explicit VideoBrain(const CoreCreateParams& params)
      : MachineBase("VideoBrain", kClockHz, kFrameClocks), link_{this}, cpu_(link_), video_host_{this},
        video_(video_host_), controls_(controller_),
        cartridge_slot_({"cartridge", "Cartridge", {"bin", "rom"}, false},
                        [](std::span<const std::uint8_t> image, const std::string&) {
                          videobrain::Cartridge::check(image);
                        },
                        [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                          cartridge_.insert(image);
                          ejected_ = ejected_ || !restored;
                        }),
        debug_(
            cpu_, [this](std::uint16_t address) { return peek(address); }, cpu_clock_),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load_firmware(params, "videobrain.resident1", first_rom_);
    load_firmware(params, "videobrain.resident2", second_rom_);
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    fit_expander(params);

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(scratchpad_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    controls_.sample(input);

    if (expander_) {
      expander_->sample(input);
    }

    // Master Control, and the lever that ejects a cartridge, reset the CPU and the video chip for a field's length.
    const bool pressed = controls_.master_control() || reset_held_ || ejected_;
    const bool resets = pressed && !master_held_;
    master_held_ = pressed;
    ejected_ = false;
    if (resets) {
      video_.reset();
      cpu_.reset();
      if (expander_) {
        expander_->reset();
      }
    }
    while (frame_cycle_ < kFrameClocks) {
      constexpr int kIdle = 8;
      cpu_clock_ += resets ? kIdle : cpu_.step();
      advance_clock(static_cast<int>(colour_clock(cpu_clock_) - clock_));
      run_video(clock_);
      if (expander_) {
        expander_->run_to(clock_);
      }
      timer_.run_to(cpu_clock_);
      cpu_.set_interrupt(timer_.interrupt());
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {video_.pixels(), Video::kWidth, Video::kHeight, Video::kWidth, kVirtualWidth, Video::kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("videobrain", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("cpu_clock", cpu_clock_);
      archive.sync("bus", bus_byte_);
      archive.sync("columns", columns_);
      archive.sync("port1", port1_);
      archive.sync("sound", sound_);
      archive.sync("blank", blank_);
      archive.sync("video_interrupt", video_interrupt_);
      archive.sync("charging", charging_);
      archive.sync("charged", charged_);
      archive.sync("charge", charge_);
      archive.sync("charge_rate", charge_rate_);
      archive.sync("charge_time", charge_time_);
      archive.sync("master_held", master_held_);
      archive.sync("ejected", ejected_);
      cpu_.sync_state(archive);
      timer_.sync_state(archive);
      video_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
      cartridge_.sync_state(archive);
    });
    if (expander_) {
      expander_->sync_state(archive);
    }
  }

private:
  static void load_firmware(const CoreCreateParams& params, const std::string& id, std::span<std::uint8_t> into) {
    const auto data = params.firmware ? params.firmware(id) : std::nullopt;
    if (!data || data->size() != into.size()) {
      throw std::runtime_error("The VideoBrain needs its firmware (" + id + "): see the firmware manager.");
    }
    std::copy(data->begin(), data->end(), into.begin());
  }

  // The Expander 1, if it is wanted and its ROM is there.
  void fit_expander(const CoreCreateParams& params) {
    if (!params.sync_settings.get_bool("expander1") || !params.firmware) {
      return;
    }
    const auto rom = params.firmware("videobrain.expander1");
    if (!rom) {
      return;
    }
    expander_ = std::make_unique<videobrain::Expander1>(*rom, kClockHz, [this](bool on) {
      expander_interrupt_ = on;
      update_external_interrupt();
    });
    expander_->attach(bay_, controller_);
    offer<TapeDeckStatus>(*expander_);
    offer<DriveLight>(*expander_);
  }
  void run_expander() {
    if (expander_) {
      expander_->run_to(colour_clock(access_time()));
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    cartridge_.power_on();
    cpu_.scratchpad.fill(0);
    bus_byte_ = 0;
    columns_ = 0;
    port1_ = 0;
    set_sound(0);
    blank_ = false;
    video_interrupt_ = false;
    charging_ = false;
    charged_ = false;
    charge_ = 0;
    charge_rate_ = 0;
    charge_time_ = clock_;
    ejected_ = false;
    timer_.reset();
    video_.power_on(kFirstLine, clock_);
    // a frame's start may be a few cycles late; the beam makes them up
    update_external_interrupt();
    cpu_.reset();
    if (expander_) {
      expander_->power_on();
    }
  }
  void reset_line() override {} // reset_held_ is Master Control

  // ---- the clocks ----
  [[nodiscard]] static std::int64_t colour_clock(std::int64_t cpu_clock) {
    return cpu_clock * kColourRatio / kCpuRatio;
  }
  // During an instruction, the CPU's clock at the access it makes.
  [[nodiscard]] std::int64_t access_time() const { return cpu_clock_ + cpu_.elapsed(); }

  void run_video(std::int64_t end) {
    // The timer may be started by the chip meanwhile. It then takes 46 cycles at the least.
    constexpr std::int64_t kStride = 32;
    while (video_.now() < end) {
      const std::int64_t due = charge_end();
      video_.run_to(least(end, video_.now() + kStride, std::max(due, video_.now())));
      if (due <= video_.now()) {
        charged_ = true;
        update_joystick_timer();
      }
    }
  }

  // The CPU goes through the buffer: it is held until the video chip has let it in.
  void wait_for_bus(bool registers) {
    const std::int64_t now = access_time();
    const std::int64_t edge = colour_clock(now) + 1;
    run_video(edge);
    const std::int64_t end = edge + video_.request_bus(registers);
    const std::int64_t clocks = (end * kCpuRatio - now * kColourRatio) / kColourRatio;
    cpu_.hold(static_cast<int>(clocks) + 1);
  }

  // ---- memory ----
  [[nodiscard]] static bool is_registers(std::uint16_t address) {
    const auto low = static_cast<std::uint16_t>(address % kSecondHalf);
    return low >= kRegisters && low < kExpansion;
  }
  // Without the video chip's registers and what the bus last held.
  [[nodiscard]] std::uint8_t peek(std::uint16_t wide) const {
    const auto address = static_cast<std::uint16_t>(wide & kAddressMask);
    if (is_registers(address)) {
      return video_.read(address & 0xFF);
    }
    if (address >= kCartridgeAgain || (address >= kCartridge && address < kSecondHalf)) {
      return cartridge_.read(address);
    }
    const std::size_t low = address % kSecondHalf;
    if (low >= kRam) {
      return ram_[low - kRam];
    }
    if (low < kRomSize) {
      return address < kSecondHalf ? first_rom_[low] : second_rom_[low];
    }
    return bus_byte_;
  }
  void poke(std::uint16_t wide, std::uint8_t value) {
    const auto address = static_cast<std::uint16_t>(wide & kAddressMask);
    if (is_registers(address)) {
      video_.write(address & 0xFF, value);
    } else if (address >= kCartridgeAgain || (address >= kCartridge && address < kSecondHalf)) {
      cartridge_.write(address, value);
    } else if (const std::size_t low = address % kSecondHalf; low >= kRam) {
      ram_[low - kRam] = value;
    }
  }

  // Which wait an access has; none for the first ROM.
  void wait_for(std::uint16_t address) {
    if (address >= kRomSize) {
      const std::size_t low = address % kSecondHalf;
      wait_for_bus(low >= kRegisters && low < kRam);
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t wide) {
    const auto address = static_cast<std::uint16_t>(wide & kAddressMask);
    wait_for(address);
    const std::uint8_t value = peek(address);
    if (address >= kRomSize) {
      bus_byte_ = value;
    }
    return value;
  }
  void write_memory(std::uint16_t wide, std::uint8_t value) {
    const auto address = static_cast<std::uint16_t>(wide & kAddressMask);
    wait_for(address);
    if (address >= kRomSize) {
      bus_byte_ = value;
    }
    poke(address, value);
  }

  // The video chip's side: the same memory in an order of its own, the second ROM first.
  [[nodiscard]] std::uint8_t video_read(std::uint16_t address) {
    if (address >= kCartridge) {
      bus_byte_ = cartridge_.read(address);
    } else if (address >= kRam) {
      bus_byte_ = ram_[address - kRam];
    } else if (address < kRomSize) {
      bus_byte_ = second_rom_[address];
    }
    return bus_byte_;
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (port) {
    case 0:
      return columns_;
    case 1:
      polled_ = true;
      run_expander();
      return static_cast<std::uint8_t>(controls_.keys(columns_, !video_.keyboard_output()) | controls_.buttons() |
                                       (port1_ & kLatched) | (expander_ ? expander_->lines() << kAccessoryShift : 0));
    case 0x0C:
    case 0x0D:
    case 0x0E:
    case 0x0F:
      return timer_.read(port);
    default:
      return 0;
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    run_video(colour_clock(access_time()));
    switch (port) {
    case 0:
      columns_ = value;
      update_charge();
      break;
    case 1: {
      const bool clocked = (value & kSoundClock) != 0 && (port1_ & kSoundClock) == 0;
      port1_ = value;
      if (expander_) {
        run_expander();
        expander_->set_lines(value >> kAccessoryShift & 3);
      }
      if (clocked) {
        set_sound(columns_ & 3);
      }
      update_joystick_timer();
      update_external_interrupt();
      break;
    }
    case 0x0C:
    case 0x0D:
    case 0x0E:
    case 0x0F:
      timer_.write(port, value, access_time());
      break;
    default:
      break;
    }
  }

  // ---- sound ----
  // Two bits through a ladder of resistors, of 120K and 56K.
  void set_sound(int bits) {
    constexpr std::array<int, 4> kLevels = {0, 2542, 4915, 7457};
    constexpr int kFullVolume = 32'767 / 3; // which leaves the headroom that the other machines' beepers do
    const int change = kLevels[static_cast<std::size_t>(bits)] - kLevels[sound_];
    if (change != 0) {
      const int step = change * kFullVolume / kLevels.back() * volume_ / 100;
      const auto within = static_cast<int>(video_.now() - (clock_ - frame_cycle_));
      synth_.add_delta(static_cast<std::uint32_t>(std::clamp(within, 0, kFrameClocks - 1)), step, step);
      sound_ = static_cast<std::uint8_t>(bits);
    }
  }

  // ---- the joysticks ----
  // The line's blanking starts the timer, if the joysticks are on, and its output stays high until the potentiometers
  // have charged a capacitor. With the joysticks off again, the end pulls the interrupt line, and the video chip
  // latches the beam's place.
  void update_joystick_timer() {
    const bool trigger = blank_ && (port1_ & kJoysticksOff) == 0;
    if (trigger && !charging_) {
      charging_ = true;
      charged_ = false;
      charge_ = 0;
      charge_rate_ = 0;
      charge_time_ = video_.now();
      update_charge();
      update_external_interrupt();
    } else if (!trigger && charging_ && charged_) {
      charging_ = false;
      update_external_interrupt();
    }
  }
  void update_charge() {
    if (!charging_ || charged_) {
      return;
    }
    charge_ += (video_.now() - charge_time_) * charge_rate_;
    charge_time_ = video_.now();
    charge_rate_ = 0;
    for (std::size_t pot = 0; pot < videobrain::Controls::kPots; ++pot) {
      if (((columns_ >> pot) & 1) != 0) {
        charge_rate_ += kChargeUnit / controls_.resistance(pot);
      }
    }
  }
  [[nodiscard]] std::int64_t charge_end() const {
    if (!charging_ || charged_ || charge_rate_ == 0) {
      return INT64_MAX;
    }
    return charge_time_ + (std::max<std::int64_t>(kFullCharge - charge_, 0) + charge_rate_ - 1) / charge_rate_;
  }

  void update_external_interrupt() {
    const bool active = video_interrupt_ || expander_interrupt_ || ((port1_ & kJoysticksOff) != 0 && !charging_);
    timer_.set_external(active);
    video_.set_external(!active);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return controls_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"videobrain"}; }

  Link link_;
  Cpu cpu_;
  devices::F3853 timer_;
  VideoHost video_host_;
  Video video_;
  videobrain::Controls controls_;
  videobrain::Cartridge cartridge_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;
  std::unique_ptr<videobrain::Expander1> expander_;
  bool expander_interrupt_ = false; // its state keeps this line, as port 1

  std::array<std::uint8_t, kRomSize> first_rom_{};
  std::array<std::uint8_t, kRomSize> second_rom_{};
  std::array<std::uint8_t, kRamSize> ram_{};

  std::int64_t cpu_clock_ = 0; // the CPU's own, since the start
  std::uint8_t bus_byte_ = 0;  // what the buffered bus last carried
  std::uint8_t columns_ = 0;   // port 0: the keyboard's columns, the potentiometers and the sound's bits
  std::uint8_t port1_ = 0;
  std::uint8_t sound_ = 0;
  int volume_ = 0;

  bool blank_ = false;
  bool video_interrupt_ = false;
  bool charging_ = false; // the 555's output
  bool charged_ = false;  // its time is up, though its trigger may hold it
  std::int64_t charge_ = 0;
  std::int64_t charge_rate_ = 0; // a cycle
  std::int64_t charge_time_ = 0; // when charge_ was counted

  bool master_held_ = false;
  bool ejected_ = false;

  F8Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain scratchpad_domain_{"Scratchpad", std::span(cpu_.scratchpad)};
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read_memory(address); }
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write_memory(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint16_t Link::interrupt_vector() { return machine_->timer_.acknowledge(); }
void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }

std::uint8_t VideoHost::video_read(std::uint16_t address) { return machine_->video_read(address); }
void VideoHost::video_interrupt() {
  machine_->video_interrupt_ = true;
  machine_->update_external_interrupt();
  machine_->video_interrupt_ = false;
  machine_->update_external_interrupt();
}
void VideoHost::horizontal_blank(bool on) {
  machine_->blank_ = on;
  machine_->update_joystick_timer();
}

class VideoBrainFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"videobrain",
                                "",
                                "VideoBrain",
                                "VideoBrain Family Computer",
                                "Vitrine contributors",
                                "The VideoBrain Family Computer: one of the first home computers with cartridges, "
                                "with an F8 processor and four joysticks.",
                                "VideoBrain Computer Company",
                                1977};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Fairchild F8 (3850), 2 MHz", "VideoBrain UV201 and UV202, 16 objects in 16 colours",
         "two bits, by the processor", "1K", "cartridge, cassettes with the Expander 1"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The one there was.", "101", {{"101", "VideoBrain Family Computer"}});
      schema.add_bool("expander1", "Expander 1",
                      "The box with two cassette recorders, which Money Minder, Information Manager and Computational "
                      "Language save on. It needs its ROM.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The television's.", 60, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"videobrain.resident1",
         "VideoBrain resident ROM 1",
         true,
         {{"9776f9b18cd4d7142e58eff45ac5ee4bc1fa5a2a", kRomSize, "UVRES 1N"}}},
        {"videobrain.resident2",
         "VideoBrain resident ROM 2",
         true,
         {{"26c5a25d1289dedf107fa43aa8dfc14692fd9ee6", kRomSize, "RESN2"}}},
        {"videobrain.expander1",
         "VideoBrain Expander 1 ROM",
         false,
         {{"e1ac7a9d654c2a70979effc744d98f21d13b4e05", videobrain::Expander1::kRomSize, "Expander 1"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return videobrain::Controls::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<VideoBrain>(params);
  }
};

} // namespace

const emu::CoreFactory& videobrain_factory() {
  static const VideoBrainFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
