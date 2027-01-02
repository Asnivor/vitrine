// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do.cpp (the ROMs, the control pad), license BSD-3-Clause,
// copyright-holders Angelo Salese, Wilbert Pol

#include "cores/threedo/threedo.h"

#include "cores/shared/arm32_debug.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/disc_slot.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/kept_memory.h"
#include "cores/shared/slot_bay.h"
#include "cores/threedo/board.h"
#include "cores/threedo/controllers.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace threedo {

using namespace vitrine::emu;

struct Model {
  const char* value;
  const char* name;
  const char* rom;
  const char* rom_name;
  const char* sha1;
  bool has_kanji;
};
constexpr std::array<Model, 4> kModels = {{
    {"fz1", "Panasonic FZ-1 R.E.A.L. (America)", "threedo.fz1", "panafz1.bin",
     "34bf189111295f74d7b7dfc1f304d98b8d36325a", false},
    {"fz10", "Panasonic FZ-10 R.E.A.L. (America)", "threedo.fz10", "panafz10.bin",
     "3c912300775d1ad730dc35757e279c274c0acaad", false},
    {"goldstar", "GoldStar GDO-101M (America)", "threedo.goldstar", "goldstar.bin",
     "c4a2e5336f77fb5f743de1eea2cda43675ee2de7", false},
    {"try", "Sanyo IMP-21J TRY (Japan)", "threedo.try", "sanyotry.bin", "b01c53da256dde43ffec4ad3fc3adfa8d635e943",
     true},
}};
constexpr const char* kKanjiRom = "threedo.kanji";
constexpr std::size_t kSmallestRom = 0x1000;

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

std::vector<std::uint8_t> load_rom(const Model& model, const CoreCreateParams& params) {
  auto bytes = params.firmware ? params.firmware(model.rom) : std::nullopt;
  if (!bytes || bytes->size() < kSmallestRom || bytes->size() > Board::kRomSize ||
      !std::has_single_bit(bytes->size())) {
    throw std::runtime_error(std::string("The ") + model.name + " needs its ROM, " + model.rom_name +
                             " of 1M: see the firmware manager.");
  }
  return std::move(*bytes);
}

std::vector<std::uint8_t> load_kanji(const Model& model, const CoreCreateParams& params) {
  if (!model.has_kanji || !params.firmware)
    return {};
  auto bytes = params.firmware(kKanjiRom);
  return bytes && bytes->size() == Board::kRomSize ? std::move(*bytes) : std::vector<std::uint8_t>{};
}

constexpr int kMostPads = 4;
constexpr std::array<const char*, 2> kHeldSettings = {"player1", "player2"}; // the others have pads

class Machine final : public MachineBase {
public:
  Machine(const Model& model, const CoreCreateParams& params)
      : MachineBase("3DO", Board::kClock, Board::kFrameTicks),
        board_(std::make_unique<Board>(load_rom(model, params), load_kanji(model, params))),
        disc_slot_("cdrom", "Disc", [this](const devices::optical::CdImage* disc, bool restored) {
          board_->clio.drive.insert(disc, restored);
        }) {
    const auto players = static_cast<std::size_t>(params.sync_settings.get_int("pads"));
    for (std::size_t index = 0; index < players; ++index) {
      const auto kind = index < kHeldSettings.size()
                            ? Hand::kind_of(params.sync_settings.get_string(kHeldSettings[index]))
                            : Hand::Kind::Pad;
      hands_.emplace_back(controller_, static_cast<int>(index) + 1, kind);
    }
    add_power_buttons();
    bay_.attach(disc_slot_);
    bay_.attach(memory_.slot());
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_ram_domain_);
    add_domain(nvram_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(battery_);
    offer_debugger(debug_);
    put_settings(params.settings);
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    read_hands(input);
    const int ticks = board_->run_field();
    constexpr int kLoudest = 100;
    for (const Board::Sample& sample : board_->samples()) {
      const std::array<std::int32_t, 2> levels{sample.left * volume_ / kLoudest, sample.right * volume_ / kLoudest};
      synth_.add_delta(static_cast<std::uint32_t>(std::clamp(sample.time, 0, ticks - 1)), levels[0] - output_[0],
                       levels[1] - output_[1]);
      output_ = levels;
    }
    polled_ = was_read_ = board_->take_polled();
    advance_clock(ticks);
    return end_frame(flags, ticks);
  }

  [[nodiscard]] VideoView video() const override {
    return {board_->display.picture(), Display::kWidth, Display::kHeight,
            Display::kWidth,           Display::kWidth, Display::kHeight};
  }

  void put_settings(const SettingsValues& settings) override { volume_ = static_cast<int>(settings.get_int("volume")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("threedo", 3, [&] {
      disc_slot_.sync_state(archive);
      if (archive.section_version() >= 2) {
        memory_.slot().sync_state(archive);
      }
      battery_.sync_state(archive);
      board_->sync_state(archive);
      archive.sync_array("output", std::span(output_));
      if (archive.section_version() >= 3) {
        for (Hand& hand : hands_) {
          hand.sync_state(archive);
        }
        archive.sync("was_read", was_read_);
      }
    });
  }

private:
  void power_on() override { board_->power_on(); }
  void reset_line() override { board_->power_on(); } // no model has a reset button that keeps the memory

  // The controllers' bytes, one behind the other, as the words that Madam takes in. After the last come ones.
  void read_hands(const InputFrame& input) {
    std::array<std::uint32_t, (kMostPads * Hand::kMostBytes + 3) / 4> words{};
    words.fill(0xFFFFFFFF);
    sent_.clear();
    for (Hand& hand : hands_) {
      hand.sample(input, was_read_);
      hand.send(sent_);
    }
    for (std::size_t at = 0; at < sent_.size(); ++at) {
      const unsigned shift = 24 - 8 * (at % 4);
      std::uint32_t& word = words[at / 4];
      word = (word & ~(0xFFU << shift)) | std::uint32_t{sent_[at]} << shift;
    }
    board_->set_players(words);
  }

  class SystemBus final : public MemoryDomain {
  public:
    explicit SystemBus(Machine& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x04000000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.board_->peek(static_cast<std::uint32_t>(address & 0x3FFFFFF));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.board_->poke(static_cast<std::uint32_t>(address & 0x3FFFFFF), value);
    }

  private:
    Machine& machine_;
  };

  // The memory in the machine's own order of bytes, though the board keeps its words turned round.
  class TurnedDomain final : public MemoryDomain {
  public:
    TurnedDomain(std::string_view name, std::span<std::uint8_t> bytes, bool writable = true)
        : name_(name), bytes_(bytes), writable_(writable) {}
    [[nodiscard]] std::string_view name() const override { return name_; }
    [[nodiscard]] std::uint64_t size() const override { return bytes_.size(); }
    [[nodiscard]] bool writable() const override { return writable_; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return bytes_[(address ^ 3) % bytes_.size()];
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      if (writable_)
        bytes_[(address ^ 3) % bytes_.size()] = value;
    }

  private:
    std::string_view name_;
    std::span<std::uint8_t> bytes_;
    bool writable_;
  };

  [[nodiscard]] std::uint32_t peek_word(std::uint32_t address) const {
    std::uint32_t word = 0;
    for (std::uint32_t i = 0; i < 4; ++i)
      word = word << 8 | board_->peek(address + i);
    return word;
  }

  std::unique_ptr<Board> board_;
  std::vector<Hand> hands_;
  std::vector<std::uint8_t> sent_;
  bool was_read_ = true; // the controllers, in the last frame
  std::array<std::int32_t, 2> output_{};
  int volume_ = 0;
  CartridgeBatteries battery_{"3DO-nvram"};
  DiscSlot disc_slot_;
  KeptMemory memory_{{"memory", "The console's memory", {"srm", "sav", "nvram", "bin"}, false},
                     battery_,
                     "nvram",
                     board_->nvram(),
                     Board::empty_nvram(),
                     plain_memory(Board::kNvramSize, "srm")};
  SlotBay bay_;
  Arm32Debug<Board::Processor> debug_{board_->cpu, "ARM60", [this](std::uint32_t at) { return peek_word(at); }};
  SystemBus bus_{*this};
  TurnedDomain ram_domain_{"DRAM", board_->ram.bytes().first(std::size_t{2} * Memory::kMegabyte)};
  TurnedDomain video_ram_domain_{"VRAM", board_->ram.video_ram()};
  TurnedDomain rom_domain_{"ROM", board_->rom().first(Board::kRomSize), false};
  ByteSpanDomain nvram_domain_{"NVRAM", board_->nvram()};
};

class ThreeDoFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"threedo",
                                "",
                                "3DO",
                                "3DO Interactive Multiplayer",
                                "Angelo Salese, Wilbert Pol, Philip Bennett, Vitrine contributors",
                                "A console of 1993 that The 3DO Company designed and others built: games on compact "
                                "discs, with chips that turn, scale and blend pictures.",
                                "The 3DO Company",
                                1993};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "ARM60, 12.5 MHz", "Madam and Clio, 640 by 480 dots mixed from 320 by 240",
         "Clio's DSP, 16 bits, 13 voices", "2M, 1M video, 32K kept", "compact disc, double speed"}};
    return kParts;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels)
        models.push_back({model.value, model.name});
      schema.add_enum("model", "Model",
                      "Who made it. They differ in their system ROM; the Japanese one has Japanese characters.",
                      kModels.front().value, std::move(models));
      schema.add_int("pads", "Controllers",
                     "How many are plugged in, one into the next. A few games take more than two.", 2, 1, kMostPads);
      const std::vector<SettingOption> kinds = {{"Pad", "Control pad"},
                                                {"Mouse", "Mouse"},
                                                {"Gun", "Light gun (GameGun)"},
                                                {"Stick", "Joystick (FlightStick)"}};
      schema.add_enum("player1", "Player 1 holds",
                      "The PC's mouse moves the mouse and aims the light gun. A joystick belongs here.", "Pad", kinds);
      schema.add_enum("player2", "Player 2 holds",
                      "Some games with a mouse or a light gun want the first player to keep a pad, and take it here.",
                      "Pad", kinds);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Model& model : kModels) {
        list.push_back({model.rom,
                        std::string(model.name) + ": the system ROM",
                        list.empty(),
                        {{model.sha1, Board::kRomSize, model.rom_name}}});
      }
      list.push_back({kKanjiRom,
                      "Japanese models: the characters",
                      false,
                      {{"884515605ee243577ab20767ef8c1a7368e4e407", Board::kRomSize, "panafz1j-kanji.bin"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 A", "Z, Pad1 A"},
            {"P1 B", "X, Pad1 B"},
            {"P1 C", "C, Pad1 X"},
            {"P1 L", "A, Pad1 LB"},
            {"P1 R", "S, Pad1 RB"},
            {"P1 Play", "Return, Pad1 Start"},
            {"P1 Stop", "Backspace, Pad1 Back"},
            {"P2 Up", "Pad2 Up, Pad2 LStickUp"},
            {"P2 Down", "Pad2 Down, Pad2 LStickDown"},
            {"P2 Left", "Pad2 Left, Pad2 LStickLeft"},
            {"P2 Right", "Pad2 Right, Pad2 LStickRight"},
            {"P2 A", "Pad2 A"},
            {"P2 B", "Pad2 B"},
            {"P2 C", "Pad2 X"},
            {"P2 L", "Pad2 LB"},
            {"P2 R", "Pad2 RB"},
            {"P2 Play", "Pad2 Start"},
            {"P2 Stop", "Pad2 Back"},
            {"P1 Mouse Left", "Mouse Left"},
            {"P1 Mouse Middle", "Mouse Middle"},
            {"P1 Mouse Right", "Mouse Right"},
            {"P1 Mouse Shift", "Left Shift"},
            {"P1 Gun Trigger", "Mouse Left"},
            {"P1 Gun Option", "Mouse Middle"},
            {"P1 Gun Offscreen", "Mouse Right"},
            {"P2 Mouse Left", "Mouse Left"},
            {"P2 Mouse Middle", "Mouse Middle"},
            {"P2 Mouse Right", "Mouse Right"},
            {"P2 Mouse Shift", "Left Shift"},
            {"P2 Gun Trigger", "Mouse Left"},
            {"P2 Gun Option", "Mouse Middle"},
            {"P2 Gun Offscreen", "Mouse Right"},
            {"P1 Stick X", "Left to Right, Pad1 LStickX"},
            {"P1 Stick Y", "Up to Down, Pad1 LStickY"},
            {"P1 Throttle", "Q to W, Pad1 RStickY"},
            {"P1 Trigger", "Space, Pad1 RT"},
            {"P1 Hat Up", "I, Pad1 Up"},
            {"P1 Hat Down", "K, Pad1 Down"},
            {"P1 Hat Left", "J, Pad1 Left"},
            {"P1 Hat Right", "L, Pad1 Right"},
            {"P2 Stick X", "Pad2 LStickX"},
            {"P2 Stick Y", "Pad2 LStickY"},
            {"P2 Throttle", "Pad2 RStickY"},
            {"P2 Trigger", "Pad2 RT"},
            {"P2 Hat Up", "Pad2 Up"},
            {"P2 Hat Down", "Pad2 Down"},
            {"P2 Hat Left", "Pad2 Left"},
            {"P2 Hat Right", "Pad2 Right"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace threedo

const emu::CoreFactory& threedo_factory() {
  static const threedo::ThreeDoFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
