// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Agon Light and its relatives: an eZ80F92 at 18.432 MHz with 512K of memory, joined by a serial line to an ESP32,
// which makes the picture and the sound and has the keyboard. Everything is counted in the eZ80's clocks. See
// docs/agon.md.

#include "cores/agon/agon.h"

#include "cores/agon/ez80_debug.h"
#include "cores/agon/keys.h"
#include "cores/agon/media.h"
#include "cores/agon/vdp.h"
#include "cores/shared/machine_base.h"
#include "devices/cpu/ez80/ez80.h"
#include "devices/io/ez80f92/ez80f92.h"
#include "devices/storage/sd_card/sd_card.h"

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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using agon::Vdp;
using devices::Ez80F92;

constexpr int kClockHz = static_cast<int>(Vdp::kClock);
constexpr int kNominalFrame = kClockHz / 60;
// The two processors run in turns of a character's time on the line between them, 1,152,000 bits a second.
constexpr int kTurn = 160;
constexpr int kLongestFrame = kClockHz / 20;

constexpr std::size_t kFlashBytes = 128 * 1024;
constexpr std::size_t kRamBytes = 512 * 1024;
constexpr std::size_t kInnerRamBytes = 8 * 1024; // on the processor's chip
constexpr std::uint32_t kInnerRamStart = 0xE000; // in the 64K that its register names
constexpr std::uint8_t kUnmapped = 0xF5;

constexpr int kVsyncPin = 1; // of port B
constexpr int kCardSelect = 0x10;
constexpr int kConsoleLine = 0; // the serial port that the ESP32 is on

constexpr int kSoundGain = 110; // the converter's 255 steps
constexpr int kLightFrames = 4; // so that a short access can be seen

// The joysticks' switches close to ground: the directions on port C and the buttons on port D.
struct StickPin {
  const char* name;
  Ez80F92::Port port;
  std::array<int, 2> pin; // of each player's
};
constexpr std::array<StickPin, 6> kStickPins{{{"Up", Ez80F92::kPortC, {1, 0}},
                                              {"Down", Ez80F92::kPortC, {3, 2}},
                                              {"Left", Ez80F92::kPortC, {5, 4}},
                                              {"Right", Ez80F92::kPortC, {7, 6}},
                                              {"Fire", Ez80F92::kPortD, {5, 4}},
                                              {"Fire 2", Ez80F92::kPortD, {7, 6}}}};

class Agon;

struct Link {
  Agon& machine;
  std::uint8_t read(std::uint32_t address);
  void write(std::uint32_t address, std::uint8_t value);
  std::uint8_t in(std::uint16_t port);
  void out(std::uint16_t port, std::uint8_t value);
  void idle(int clocks);
  void instruction_start(std::uint32_t /*pc*/) {}
};
using Cpu = devices::Ez80<Link>;

// The whole 24-bit space as the processor sees it.
class Bus final : public MemoryDomain {
public:
  explicit Bus(Agon& machine) : machine_(machine) {}
  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 0x1000000; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override;
  void poke(std::uint64_t address, std::uint8_t value) override;

private:
  Agon& machine_;
};

class Agon final : public MachineBase, private DriveLight {
  friend struct Link;
  friend class Bus;

public:
  explicit Agon(const CoreCreateParams& params)
      : MachineBase("Agon Light", kClockHz, kNominalFrame), media_(card_, fetch(params, "agon.bbcbasic")),
        keys_(controller_) {
    const auto mos = fetch(params, "agon.mos");
    if (mos.empty() || mos.size() > kFlashBytes) {
      throw std::runtime_error("The Agon needs its operating system (MOS.bin): see the firmware manager.");
    }
    std::ranges::copy(mos, flash_.begin());

    mouse_x_ = controller_.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse");
    mouse_y_ = controller_.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse");
    mouse_buttons_ = {controller_.add_button("P1 Mouse Left", "Mouse"),
                      controller_.add_button("P1 Mouse Right", "Mouse"),
                      controller_.add_button("P1 Mouse Middle", "Mouse")};
    for (std::size_t player = 0; player < sticks_.size(); ++player) {
      const std::string number = std::to_string(player + 1);
      for (std::size_t index = 0; index < kStickPins.size(); ++index) {
        sticks_[player][index] =
            controller_.add_button("P" + number + " " + kStickPins[index].name, "Joystick " + number);
      }
    }
    add_power_buttons();

    for (std::size_t colour = 0; colour < colours_.size(); ++colour) {
      const auto part = [&](int shift) { return static_cast<std::uint32_t>((colour >> shift) & 3) * 85; };
      colours_[colour] = 0xFF000000u | part(4) << 16 | part(2) << 8 | part(0);
    }
    pixels_.reserve(static_cast<std::size_t>(1024) * 768);

    add_domain(ram_domain_);
    add_domain(inner_ram_domain_);
    add_domain(bus_);
    add_domain(flash_domain_);
    offer<MediaBay>(media_);
    offer<OnScreenKeyboard>(keys_);
    offer<DriveLight>(*this);
    offer_debugger(debug_);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    read_input(input);
    polled_ = true; // the ESP32 looks at the keyboard all the time
    const std::uint32_t before = vdp_->frames();
    while (vdp_->frames() == before && frame_cycle_ < kLongestFrame) {
      run_turn();
    }
    if (light_ > 0) {
      --light_;
    }
    if (flags.render_video) {
      draw();
    }
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(kClockHz), vdp_->frame_cycles()};
  }

  [[nodiscard]] VideoView video() const override {
    // Every mode fills a screen of four by three
    const int shown = std::max(height_, width_ * 3 / 4);
    return {pixels_.data(), width_, height_, width_, shown * 4 / 3, shown};
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("agon", 2, [&] {
      archive.sync("turn", turn_);
      archive.sync("ram_first", ram_first_);
      archive.sync("ram_last", ram_last_);
      archive.sync("inner_on", inner_on_);
      archive.sync("inner_page", inner_page_);
      archive.sync("flash_page", flash_page_);
      archive.sync("flash_control", flash_control_);
      archive.sync("sound", sound_);
      archive.sync("light", light_);
      archive.sync("selected", selected_);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("inner_ram", std::span(inner_ram_));
      cpu_.sync_state(archive);
      chip_.sync_state(archive);
      media_.sync_state(archive);
      card_.sync_state(archive);
      vdp_->sync_state(archive);
      keys_.sync_state(archive);
    });
    if (archive.is_reading()) {
      draw();
    }
  }

private:
  static std::vector<std::uint8_t> fetch(const CoreCreateParams& params, std::string_view id) {
    auto bytes = params.firmware ? params.firmware(id) : std::nullopt;
    return bytes ? std::move(*bytes) : std::vector<std::uint8_t>{};
  }

  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(inner_ram_, std::uint8_t{0});
    cpu_.power_on();
    reset_line();
  }
  // The button resets both processors.
  void reset_line() override {
    vdp_.emplace();
    keys_.release_all();
    reset_processor(false);
  }
  void reset_processor(bool by_watchdog) {
    cpu_.reset();
    chip_.reset(by_watchdog);
    card_.select(false);
    selected_ = false;
    ram_first_ = 0;
    ram_last_ = 0xFF;
    inner_on_ = true;
    inner_page_ = 0xFF;
    flash_page_ = 0;
    flash_control_ = 0x88;
    clocks_ += Ez80F92::kResetClocks;
  }

  // ---- input ----
  void read_input(const InputFrame& input) {
    keys_.update(input, vdp_->keyboard);
    int buttons = 0;
    for (std::size_t button = 0; button < mouse_buttons_.size(); ++button) {
      buttons |= input.pressed(mouse_buttons_[button]) ? 1 << button : 0;
    }
    vdp_->move_mouse(input.axis(mouse_x_), input.axis(mouse_y_), 0, static_cast<std::uint8_t>(buttons));
    std::array<int, 3> pins{0xFF, 0xFF, 0xFF};
    for (std::size_t player = 0; player < sticks_.size(); ++player) {
      for (std::size_t index = 0; index < kStickPins.size(); ++index) {
        if (input.pressed(sticks_[player][index])) {
          pins[kStickPins[index].port] &= ~(1 << kStickPins[index].pin[player]);
        }
      }
    }
    for (const Ez80F92::Port port : {Ez80F92::kPortC, Ez80F92::kPortD}) {
      for (int pin = 0; pin < 8; ++pin) {
        if (port != Ez80F92::kPortD || pin >= 4) { // the others are the ESP32's line
          chip_.set_pin(port, pin, ((pins[port] >> pin) & 1) != 0);
        }
      }
    }
  }

  // ---- the clock ----
  void run_turn() {
    while (turn_ < kTurn) {
      step();
      turn_ += clocks_;
      clock_ += clocks_;
      clocks_ = 0;
      told_ = 0;
    }
    turn_ -= kTurn;
    const auto start = static_cast<std::uint32_t>(frame_cycle_);
    frame_cycle_ += kTurn;

    exchange_characters();
    vdp_->run(kTurn);
    chip_.set_pin(Ez80F92::kPortB, kVsyncPin, vdp_->vsync());

    steps_.clear();
    vdp_->audio.run(kTurn, steps_);
    for (const auto& step : steps_) {
      const int change = (step.level - sound_) * kSoundGain;
      synth_.add_delta(start + step.at, change, change);
      sound_ = step.level;
    }
  }

  void step() {
    const int number = chip_.interrupt();
    if (number >= 0 && cpu_.accepts_interrupt()) {
      cpu_.interrupt(static_cast<std::uint8_t>(number));
      interrupted_ = true;
    } else {
      debug_.instruction(cpu_.pc(), interrupted_);
      interrupted_ = false;
      cpu_.step();
    }
    pass_time();
    take_character();
    switch (chip_.take_watchdog()) {
    case Ez80F92::Watchdog::kNothing:
      break;
    case Ez80F92::Watchdog::kNmi:
      cpu_.request_nmi();
      break;
    case Ez80F92::Watchdog::kReset:
      reset_processor(true);
      break;
    }
  }
  // Tells the chip's own devices what has gone by.
  void pass_time() {
    chip_.advance(clocks_ - told_);
    told_ = clocks_;
  }

  // ---- the line between the processors ----
  void exchange_characters() {
    chip_.set_clear_to_send(kConsoleLine, vdp_->ready());
    if (vdp_->has_output() && (!vdp_->full_duplex() || chip_.request_to_send(kConsoleLine))) {
      const std::uint8_t value = vdp_->take_output();
      if (chip_.character_clocks(kConsoleLine) == kTurn) {
        chip_.receive(kConsoleLine, value);
      }
    }
  }
  // After each instruction, because the port keeps no more than one that has gone.
  void take_character() {
    std::uint8_t value = 0;
    if (chip_.take_sent(kConsoleLine, value) && chip_.character_clocks(kConsoleLine) == kTurn) {
      vdp_->receive(value); // at another speed it would be noise
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t* inner_ram(std::uint32_t address) {
    return inner_on_ && address >> 16 == inner_page_ && (address & 0xFFFF) >= kInnerRamStart
               ? &inner_ram_[(address & 0xFFFF) - kInnerRamStart]
               : nullptr;
  }
  [[nodiscard]] bool flash_on() const { return (flash_control_ & 0x08) != 0; }
  [[nodiscard]] bool in_flash(std::uint32_t address) const { return address >> 17 == flash_page_ >> 1 && flash_on(); }
  [[nodiscard]] bool in_ram(std::uint32_t address) const {
    return address >> 16 >= ram_first_ && address >> 16 <= ram_last_;
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) {
    if (const std::uint8_t* inner = inner_ram(address)) {
      return *inner;
    }
    if (in_flash(address)) {
      return flash_[address % kFlashBytes];
    }
    return in_ram(address) ? ram_[address % kRamBytes] : kUnmapped;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (std::uint8_t* inner = inner_ram(address)) {
      *inner = value;
    } else if (!in_flash(address) && in_ram(address)) {
      ram_[address % kRamBytes] = value;
    }
  }
  std::uint8_t read(std::uint32_t address) {
    if (in_flash(address) && inner_ram(address) == nullptr) {
      clocks_ += flash_control_ >> 5; // its wait states
    }
    ++clocks_;
    return peek(address);
  }
  void write(std::uint32_t address, std::uint8_t value) {
    ++clocks_;
    poke(address, value);
  }

  // ---- registers ----
  std::uint8_t in(std::uint16_t port) {
    pass_time();
    ++clocks_;
    if (Ez80F92::has(port)) {
      return chip_.read(port);
    }
    switch (port) {
    case 0xA8:
      return ram_first_;
    case 0xA9:
      return ram_last_;
    case 0xB4:
      return inner_on_ ? 0x80 : 0;
    case 0xB5:
      return inner_page_;
    case 0xF7:
      return flash_page_;
    case 0xF8:
      return flash_control_;
    default:
      return 0;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    pass_time();
    ++clocks_;
    debug_.port_write(port, value);
    if (Ez80F92::has(port)) {
      chip_.write(port, value);
      const bool select = (chip_.driven(Ez80F92::kPortB) & ~chip_.output(Ez80F92::kPortB) & kCardSelect) != 0;
      if (select != selected_) { // each time begins a command
        selected_ = select;
        card_.select(select);
      }
      std::uint8_t sent = 0;
      if (chip_.take_spi(sent)) {
        chip_.answer_spi(card_.exchange(sent));
        light_ = select ? kLightFrames : light_;
      }
      return;
    }
    switch (port) {
    case 0xA8:
      ram_first_ = value;
      break;
    case 0xA9:
      ram_last_ = value;
      break;
    case 0xB4:
      inner_on_ = (value & 0x80) != 0;
      break;
    case 0xB5:
      inner_page_ = value;
      break;
    case 0xF7:
      flash_page_ = value & 0xFE;
      break;
    case 0xF8:
      flash_control_ = value;
      break;
    default:
      break;
    }
  }

  // ---- the picture ----
  void draw() {
    width_ = vdp_->frame_width();
    height_ = vdp_->frame_height();
    const auto frame = vdp_->frame();
    pixels_.resize(frame.size());
    std::ranges::transform(frame, pixels_.begin(), [&](std::uint8_t colour) { return colours_[colour & 0x3F]; });
  }

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return light_ > 0; }
  [[nodiscard]] std::string light_label() const override { return "SD card"; }

  std::vector<std::uint8_t> flash_ = std::vector<std::uint8_t>(kFlashBytes, 0xFF);
  std::vector<std::uint8_t> ram_ = std::vector<std::uint8_t>(kRamBytes);
  std::array<std::uint8_t, kInnerRamBytes> inner_ram_{};
  Link link_{*this};
  Cpu cpu_{link_};
  Ez80F92 chip_{kClockHz};
  devices::SdCard card_;
  std::optional<Vdp> vdp_;
  agon::Media media_;
  agon::Keys keys_;

  int turn_ = 0;   // clocks of this turn that have gone by
  int clocks_ = 0; // of the instruction so far
  int told_ = 0;   // ...that the chip's devices know of
  bool interrupted_ = false;
  std::uint8_t ram_first_ = 0; // chip select 0's pages
  std::uint8_t ram_last_ = 0xFF;
  bool inner_on_ = true;
  std::uint8_t inner_page_ = 0xFF;
  std::uint8_t flash_page_ = 0;
  std::uint8_t flash_control_ = 0x88;
  int sound_ = 0;
  bool selected_ = false; // the card
  int light_ = 0;         // frames
  std::vector<agon::AudioProcessor::Step> steps_;

  std::array<std::uint32_t, 64> colours_{};
  std::vector<std::uint32_t> pixels_;
  int width_ = 640;
  int height_ = 480;

  std::size_t mouse_x_ = 0;
  std::size_t mouse_y_ = 0;
  std::array<std::size_t, 3> mouse_buttons_{};
  std::array<std::array<std::size_t, kStickPins.size()>, 2> sticks_{};

  agon::Ez80Debug<Cpu> debug_{cpu_, [this](std::uint32_t address) { return peek(address & 0xFFFFFF); }, clock_};
  Bus bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain inner_ram_domain_{"On-chip RAM", std::span(inner_ram_)};
  ByteSpanDomain flash_domain_{"Flash", std::span(flash_), false};
};

std::uint8_t Link::read(std::uint32_t address) { return machine.read(address); }
void Link::write(std::uint32_t address, std::uint8_t value) { machine.write(address, value); }
std::uint8_t Link::in(std::uint16_t port) { return machine.in(port); }
void Link::out(std::uint16_t port, std::uint8_t value) { machine.out(port, value); }
void Link::idle(int clocks) { machine.clocks_ += clocks; }

std::uint8_t Bus::peek(std::uint64_t address) const {
  return machine_.peek(static_cast<std::uint32_t>(address & 0xFFFFFF));
}
void Bus::poke(std::uint64_t address, std::uint8_t value) {
  machine_.poke(static_cast<std::uint32_t>(address & 0xFFFFFF), value);
}

class AgonFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"agon",
                                "",
                                "Agon Light",
                                "Agon Light",
                                "Vitrine contributors",
                                "Bernardo Kastrup's open computer for programs in BBC BASIC: an eZ80 at 18 MHz, with a "
                                "second processor for the picture, sprites and sound.",
                                "The Byte Attic",
                                2022};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr const char* kCpu = "Zilog eZ80F92, 18.432 MHz";
    static constexpr const char* kVideo = "ESP32 (agon-vdp), 320x200 to 1024x768, 64 colours, sprites";
    static constexpr const char* kSound = "ESP32, up to 32 channels";
    static constexpr const char* kMemory = "512K and 8K, 128K flash";
    static constexpr emu::ModelParts kParts[] = {
        {"light", kCpu, kVideo, kSound, kMemory, "SD card"},
        {"light2", kCpu, kVideo, kSound, kMemory, "SD card"},
        {"console8", kCpu, kVideo, kSound, kMemory, "SD card"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "They run the same programs. The Console8 has sockets for a mouse and two joysticks; on the "
                      "others these go to the row of pins at the side.",
                      "light", {{"light", "Agon Light"}, {"light2", "AgonLight2"}, {"console8", "Agon Console8"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"agon.mos",
         "Agon MOS, the operating system in the eZ80's flash",
         true,
         {{"8d8d1feab2b8dec6c5e253555fc140ca0802f5fd", 108490, "MOS.bin"}}},
        {"agon.bbcbasic",
         "BBC BASIC for Agon 1.06, which is put on the card with a BASIC program",
         false,
         {{"124d9b3f146cd66d1018cdd38e8849a521fbb0ca", 16201, "bbcbasic.bin"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = agon::Keys::bindings();
    bindings["P1 Mouse Left"] = "Mouse Left";
    bindings["P1 Mouse Right"] = "Mouse Right";
    bindings["P1 Mouse Middle"] = "Mouse Middle";
    for (const std::string player : {"1", "2"}) {
      const std::string from = "P" + player + " ";
      const std::string host = "Pad" + player + " ";
      for (const std::string way : {"Up", "Down", "Left", "Right"}) {
        bindings[from + way] = host + way + ", " + host + "LStick" + way;
      }
      bindings[from + "Fire"] = host + "A";
      bindings[from + "Fire 2"] = host + "B";
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Agon>(params); }
};

} // namespace

const emu::CoreFactory& agon_factory() {
  static const AgonFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
