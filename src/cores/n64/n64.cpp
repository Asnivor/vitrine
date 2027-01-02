// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/n64/n64.h"

#include "common/sha1.h"
#include "cores/n64/debug.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/cartridge/n64/n64_header.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace n64 {
using namespace vitrine::emu;

namespace {
struct Model {
  const char* id;
  const char* name;
  Region region;
};

constexpr Model kModels[] = {
    {"us", "NUS-001 (USA)", Region::Ntsc}, {"jp", "NUS-001 (Japan)", Region::Ntsc},
    {"eu", "NUS-001 (Europe)", Region::Pal}, {"au", "NUS-001 (Australia)", Region::Pal},
    {"br", "NUS-001 (Brazil)", Region::Mpal},
};
constexpr const char* kNtsc = "n64.pif.ntsc";
constexpr const char* kPal = "n64.pif.pal";

void check_cartridge(std::span<const std::uint8_t> bytes, const std::string&) {
  if (!devices::n64_header(bytes).valid() || bytes.size() < 4096 || (bytes.size() & 3) || bytes.size() > 0xfc00000) {
    throw std::runtime_error("Expected a Nintendo 64 cartridge with a complete boot block.");
  }
}

// Memory that the drawing may be busy with, on its own thread.
class DrawingDomain final : public MemoryDomain {
public:
  DrawingDomain(Machine& board, std::string name, std::span<std::uint8_t> bytes)
      : board_(board), bytes_(std::move(name), bytes) {}
  void rebind(std::span<std::uint8_t> bytes) { bytes_.rebind(bytes); }
  std::string_view name() const override { return bytes_.name(); }
  std::uint64_t size() const override { return bytes_.size(); }
  std::uint8_t peek(std::uint64_t address) const override {
    board_.settle_drawing();
    return bytes_.peek(address);
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    board_.settle_drawing();
    bytes_.poke(address, value);
    board_.drawing_changed();
  }

private:
  Machine& board_;
  ByteSpanDomain bytes_;
};

class Domain final : public MemoryDomain {
public:
  Domain(Machine& board, std::string_view name, std::uint32_t base, std::uint32_t length, bool writable = true)
      : board_(board), name_(name), base_(base), length_(length), writable_(writable) {}
  std::string_view name() const override { return name_; }
  std::uint64_t size() const override { return length_; }
  void resize(std::uint32_t size) { length_ = size; }
  Endian endian() const override { return Endian::Big; }
  int word_size() const override { return 4; }
  bool writable() const override { return writable_; }
  std::uint8_t peek(std::uint64_t offset) const override {
    if (!length_) {
      return 0;
    }
    const auto address = base_ + static_cast<std::uint32_t>(offset % length_);
    return static_cast<std::uint8_t>(board_.peek(address) >> (8 * (3 - (address & 3))));
  }
  void poke(std::uint64_t offset, std::uint8_t value) override {
    if (writable_ && length_) {
      board_.poke(base_ + static_cast<std::uint32_t>(offset % length_), value);
    }
  }

private:
  Machine& board_;
  std::string_view name_;
  std::uint32_t base_, length_;
  bool writable_;
};
} // namespace

struct Button {
  const char* name;
  std::uint16_t bit;
  const char* pad;
  const char* first;
  const char* second;
};

constexpr Button kButtons[] = {
    {"A", 0x8000, "A", "X", "M"}, {"B", 0x4000, "X", "Z", "N"},
    {"Z", 0x2000, "B", "C", "B"}, {"Start", 0x1000, "Start", "Return", "Space"},
    {"DPad Up", 0x0800, "Up", "W", "2"}, {"DPad Down", 0x0400, "Down", "S", "3"},
    {"DPad Left", 0x0200, "Left", "A", "1"}, {"DPad Right", 0x0100, "Right", "D", "4"},
    {"L", 0x0020, "LB", "Q", "R"}, {"R", 0x0010, "RB", "E", "Y"},
    {"C Up", 0x0008, "RStickUp", "I", "Keypad 8"}, {"C Down", 0x0004, "RStickDown", "K", "Keypad 5"},
    {"C Left", 0x0002, "RStickLeft", "J", "Keypad 4"}, {"C Right", 0x0001, "RStickRight", "L", "Keypad 6"}};

struct Pad {
  std::array<std::size_t, std::size(kButtons)> buttons{};
  std::size_t x = 0, y = 0;
  bool connected = false;
};

// A file-backed Controller Pak takes the place of the built-in battery
// while inserted. The media queue owns the bytes, including ejected Paks.
class ControllerPakSlot final : public QueuedSlot<std::vector<std::uint8_t>> {
public:
  ControllerPakSlot(Machine& board, ByteSpanDomain& domain, unsigned port)
      : QueuedSlot({"mpk" + std::to_string(port + 1), "P" + std::to_string(port + 1) + " Controller Pak",
                    {"mpk"}, true}),
        board_(board), domain_(domain), port_(port) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    if (image.size() != 32768) {
      throw std::runtime_error("A Nintendo 64 Controller Pak image must contain exactly 32 KiB.");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    return enqueue(std::move(name), hash, std::move(image));
  }

  std::optional<MediaBay::Written> written(std::size_t index) const override {
    if (index >= queue_.size()) {
      return std::nullopt;
    }
    const auto& entry = queue_.entries()[index];
    if (fnv1a64(std::as_bytes(std::span(entry.value))) == entry.hash) {
      return std::nullopt;
    }
    return MediaBay::Written{entry.value, "mpk"};
  }

  void sync_state(StateArchive& archive) {
    archive.section("slot_" + slot_.id, 1, [&] {
      sync_queue(archive);
      for (auto& entry : queue_.entries()) {
        archive.sync_array("image", std::span(entry.value));
      }
    });
  }

private:
  void changed(bool) override {
    auto* entry = queue_.current_entry();
    board_.insert_pak(port_, entry ? std::span(entry->value) : std::span<std::uint8_t>{});
    domain_.rebind(board_.active_memory(port_));
  }

  Machine& board_;
  ByteSpanDomain& domain_;
  unsigned port_;
};

class Console final : public MachineBase {
public:
  Console(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, 93'750'000, model.region == Region::Pal ? 1'877'990 : 1'567'043), region_(model.region),
        expansion_(params.sync_settings.get_bool("expansion_pak")),
        slot_({"cartridge", "Cartridge", {"z64", "v64", "n64", "bin"}, false}, check_cartridge,
              [this](std::span<const std::uint8_t> bytes, const std::string&, bool restored) {
                batteries_.remove();
                if (bytes.empty()) {
                  cartridge_ = {};
                } else {
                  cartridge_.load(bytes);
                }
                cartridge_id_ = sha1_hex(std::as_bytes(cartridge_.bytes()));
                boot(restored);
                bind_batteries();
              }) {
    // NTSC IPL2 would give Brazilian cartridges the NTSC TV type.
    if (params.firmware && region_ != Region::Mpal) {
      if (auto rom = params.firmware(region_ == Region::Pal ? kPal : kNtsc)) {
        firmware_ = std::move(*rom);
      }
    }
    add_power_buttons();
    word_ = controller_.add_axis("VRU Word", {0, 256, 0}, "Voice");
    board_.set_heart_rate(static_cast<unsigned>(params.sync_settings.get_int("bio_bpm")));
    const auto mouse = params.sync_settings.get_string("mouse");
    if (mouse != "none") {
      mouse_port_ = static_cast<unsigned>(mouse.front() - '1');
      mouse_left_ = controller_.add_button("Mouse Left", "Mouse");
      mouse_right_ = controller_.add_button("Mouse Right", "Mouse");
      mouse_x_ = controller_.add_axis("Mouse X", {-127, 127, 0}, "Mouse");
      mouse_y_ = controller_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse");
    }
    bay_.attach(slot_);
    for (unsigned port = 0; port < pads_.size(); ++port) {
      const auto number = std::to_string(port + 1);
      const auto name = "P" + number + " ";
      auto& pad = pads_[port];
      pad.connected = params.sync_settings.get_bool("pad" + number);
      const auto pak = params.sync_settings.get_string("pak" + number);
      board_.set_pak(port, pak == "memory" ? Machine::Pak::Memory :
                           pak == "rumble" ? Machine::Pak::Rumble :
                           pak == "transfer" ? Machine::Pak::Transfer :
                           pak == "bio" ? Machine::Pak::Bio : Machine::Pak::None);
      pak_domains_[port].rebind(board_.pak_memory(port));
      transfers_[port] = std::make_unique<ImageSlot>(
          MediaSlot{"transfer" + number, name + "Transfer Pak", {"gb", "gbc", "sgb"}, false},
          [](std::span<const std::uint8_t> image, const std::string&) { devices::GameBoyCartridge::check(image); },
          [this, port](std::span<const std::uint8_t> image, const std::string&, bool) {
            batteries_.remove();
            board_.change_game_boy(port, image);
            assign_copy(port);
            gb_domains_[port].rebind(board_.game_boy(port).battery_memory());
            bind_batteries();
          });
      bay_.attach(*transfers_[port]);
      for (unsigned i = 0; i < pad.buttons.size(); ++i) {
        pad.buttons[i] = controller_.add_button(name + kButtons[i].name, "Controls");
      }
      pad.x = controller_.add_axis(name + "X Axis", {-80, 80, 0}, "Controls");
      pad.y = controller_.add_axis(name + "Y Axis", {-80, 80, 0}, "Controls");
    }
    for (unsigned port = 0; port < pak_slots_.size(); ++port) {
      pak_slots_[port] = std::make_unique<ControllerPakSlot>(board_, pak_domains_[port], port);
      bay_.attach(*pak_slots_[port]);
    }
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    add_domain(ram_);
    add_domain(bus_);
    add_domain(hidden_);
    add_domain(dmem_);
    add_domain(imem_);
    add_domain(tmem_);
    add_domain(pif_);
    add_domain(rom_);
    add_domain(eeprom_);
    add_domain(sram_);
    add_domain(flash_);
    add_domain(rtc_);
    for (auto& domain : pak_domains_) {
      add_domain(domain);
    }
    add_domain(motors_);
    for (auto& domain : gb_domains_) {
      add_domain(domain);
    }
    put_settings(params.settings);
    power_on();
  }

  void put_settings(const SettingsValues& settings) override {
    board_.draw_aside(settings.get_bool("drawing_aside"));
    board_.use_recompiler(settings.get_bool("recompiler"));
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    board_.select_word(static_cast<unsigned>(input.axis(word_)));
    for (unsigned port = 0; port < pads_.size(); ++port) {
      if (port == mouse_port_ && !board_.has_accessory_image(port)) {
        board_.set_mouse(port, input.pressed(mouse_left_), input.pressed(mouse_right_),
                         input.axis(mouse_x_), input.axis(mouse_y_));
        continue;
      }
      const auto& pad = pads_[port];
      std::uint16_t buttons = 0;
      for (unsigned i = 0; i < pad.buttons.size(); ++i) {
        if (input.pressed(pad.buttons[i])) {
          buttons |= kButtons[i].bit;
        }
      }
      board_.set_pad(port, pad.connected, buttons, input.axis(pad.x), input.axis(pad.y));
    }
    board_.begin_audio(synth_, deadline_);
    auto& cpu = board_.cpu();
    std::uint64_t end = 0;
    while (end == 0) {
      const bool watching = debug_.watching() && !cartridge_.bytes().empty();
      if (watching) {
        debug_.instruction(static_cast<std::uint32_t>(cpu.pc()), false);
      }
      end = board_.run_field(deadline_, watching ? cpu.clocks() + 1 : UINT64_MAX);
    }
    board_.settle_picture();
    const auto cycles = static_cast<int>(end - deadline_);
    deadline_ = end;
    advance_clock(cycles);
    return end_frame(flags, cycles);
  }

  Rational refresh_rate() const override { return board_.field_rate(); }
  VideoView video() const override { return video_.view(); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("n64", 6, [&] {
      slot_.sync_state(archive);
      for (auto& slot : transfers_) {
        slot->sync_state(archive);
      }
      for (auto& slot : pak_slots_) {
        slot->sync_state(archive);
      }
      const auto previous = copies_;
      archive.sync_array("gb_copies", std::span(copies_));
      if (previous != copies_) {
        batteries_.remove();
        bind_batteries();
      }
      batteries_.sync_state(archive);
      board_.sync_state(archive);
      video_.sync_state(archive);
      archive.sync("deadline", deadline_);
    });
    if (archive.is_reading()) {
      hidden_.rebind(board_.hidden());
    }
  }

private:
  // Identical ROMs can be present in several Transfer Paks. Keep the
  // first copy's portable save key and never renumber a live cartridge.
  void assign_copy(unsigned port) {
    const auto rom = board_.game_boy(port).rom();
    auto& id = game_ids_[port];
    id = rom.empty() ? std::string{} : "gb-" + sha1_hex(std::as_bytes(rom));
    copies_[port] = 0;
    if (rom.empty()) {
      return;
    }
    std::array<bool, 4> used{};
    for (unsigned i = 0; i < pads_.size(); ++i) {
      if (port != i && game_ids_[i] == id && copies_[i] < used.size()) {
        used[copies_[i]] = true;
      }
    }
    while (used[copies_[port]]) {
      ++copies_[port];
    }
  }

  void bind_batteries() {
    auto save = board_.eeprom().empty() ? board_.sram() : board_.eeprom();
    const auto& id = cartridge_id_;
    if (!board_.flash().empty()) {
      const std::vector<std::uint8_t> erased(board_.flash().size(), 0xff);
      batteries_.add(id, board_.flash(), erased);
    } else if (!save.empty()) {
      batteries_.add(id, save);
    }
    if (!board_.rtc().empty()) {
      batteries_.add(id + "-rtc", board_.rtc(), Machine::kInitialRtc);
    }
    for (unsigned port = 0; port < pads_.size(); ++port) {
      auto memory = board_.pak_memory(port);
      if (!memory.empty()) {
        batteries_.add("pak" + std::to_string(port + 1), memory, Machine::blank_pak(port));
      }
      auto& gb = board_.game_boy(port);
      if (gb.has_battery() && !gb.battery_memory().empty()) {
        auto key = game_ids_[port];
        if (copies_[port]) {
          key += "-" + std::to_string(copies_[port]);
        }
        batteries_.add(std::move(key), gb.battery_memory());
      }
    }
  }

  void power_on() override { boot(false); }
  void boot(bool restored) {
    if (!restored) {
      synth_.clear();
    }
    deadline_ = 0;
    rom_.resize(static_cast<std::uint32_t>(cartridge_.bytes().size()));
    const std::span<const std::uint8_t> pif = firmware_;
    board_.power(cartridge_, expansion_, cartridge_.bytes().empty() ? pif.first(0) : pif, region_);
    eeprom_.rebind(board_.eeprom());
    sram_.rebind(board_.sram());
    flash_.rebind(board_.flash());
    rtc_.rebind(board_.rtc());
    hidden_.rebind(board_.hidden());
    video_.power(region_ == Region::Pal);
    board_.connect_video(video_);
  }
  void reset_line() override { power_on(); }

  Video video_;
  std::array<Pad, 4> pads_{};
  unsigned mouse_port_ = 4;
  std::size_t word_ = 0;
  std::size_t mouse_left_ = 0, mouse_right_ = 0, mouse_x_ = 0, mouse_y_ = 0;
  Region region_;
  bool expansion_;
  std::uint64_t deadline_ = 0;
  std::vector<std::uint8_t> firmware_;
  Cartridge cartridge_;
  std::string cartridge_id_;
  std::array<std::string, 4> game_ids_{};
  std::array<std::uint8_t, 4> copies_{};
  CartridgeBatteries batteries_{"Nintendo64-cartridges"};
  Machine board_;
  Debug debug_{board_};
  ImageSlot slot_;
  std::array<std::unique_ptr<ImageSlot>, 4> transfers_;
  std::array<std::unique_ptr<ControllerPakSlot>, 4> pak_slots_;
  SlotBay bay_;
  Domain ram_{board_, "RDRAM", 0, expansion_ ? 0x800000u : 0x400000u};
  Domain bus_{board_, "System Bus", 0, 0x20000000};
  DrawingDomain hidden_{board_, "Hidden bits", {}};
  ByteSpanDomain eeprom_{"EEPROM", {}};
  ByteSpanDomain sram_{"SRAM", {}};
  ByteSpanDomain flash_{"FlashRAM", {}};
  ByteSpanDomain rtc_{"Cartridge RTC", {}};
  std::array<ByteSpanDomain, 4> pak_domains_{{
      {"P1 Controller Pak", {}}, {"P2 Controller Pak", {}}, {"P3 Controller Pak", {}}, {"P4 Controller Pak", {}}}};
  ByteSpanDomain motors_{"Rumble motors", board_.motors(), false};
  std::array<ByteSpanDomain, 4> gb_domains_{{
      {"P1 Game Boy RAM", {}}, {"P2 Game Boy RAM", {}}, {"P3 Game Boy RAM", {}}, {"P4 Game Boy RAM", {}}}};
  DrawingDomain tmem_{board_, "TMEM", board_.tmem()};
  Domain dmem_{board_, "SP DMEM", 0x04000000, 4096};
  Domain imem_{board_, "SP IMEM", 0x04001000, 4096};
  Domain pif_{board_, "PIF RAM", 0x1fc007c0, 64};
  Domain rom_{board_, "Cartridge", 0x10000000, 0, false};
};

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"n64", "N64", "Nintendo 64", "Nintendo 64", "Vitrine contributors",
                                "Nintendo's 1996 cartridge console with the Reality Coprocessor.", "Nintendo", 1996};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = [] {
      std::vector<ModelParts> parts;
      for (const auto& model : kModels) {
        parts.push_back({model.id, "NEC VR4300, 93.75 MHz", "Reality Coprocessor, 62.5 MHz", "16-bit stereo",
                         "4M, 8M with Expansion Pak", "Game Pak"});
      }
      return parts;
    }();
    return kParts;
  }

  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> options;
      for (const auto& model : kModels) {
        options.push_back({model.id, model.name});
      }
      schema.add_enum("model", "Model", "Selects the video clock and boot ROM.", "us", std::move(options));
      schema.add_bool("expansion_pak", "Expansion Pak", "Add 4 MiB of RDRAM to the console.", true);
      schema.add_enum("mouse", "Mouse", "Replace the controller in this port with a two-button mouse.", "none",
                      {{"none", "None"}, {"1", "Port 1"}, {"2", "Port 2"}, {"3", "Port 3"}, {"4", "Port 4"}});
      schema.add_int("bio_bpm", "Bio Sensor heart rate", "Simulated beats per minute.", 60, 30, 180);
      for (unsigned i = 1; i <= 4; ++i) {
        const auto number = std::to_string(i);
        schema.add_bool("pad" + number, "Controller " + number, "Connect a gamepad to port " + number + ".", i == 1);
        schema.add_enum("pak" + number, "P" + number + " accessory", "Accessory inserted in controller " + number + ".",
                        "none", {{"none", "None"}, {"memory", "Controller Pak"}, {"rumble", "Rumble Pak"},
                                 {"transfer", "Transfer Pak"}, {"bio", "Bio Sensor"}});
      }
      return schema;
    }();
    return kSync;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings;
    for (unsigned i = 1; i <= 4; ++i) {
      const auto name = "P" + std::to_string(i) + " ";
      const auto pad = "Pad" + std::to_string(i) + " ";
      for (const auto& button : kButtons) {
        std::string key;
        if (i <= 2) {
          key = std::string(i == 1 ? button.first : button.second) + ", ";
        }
        bindings[name + button.name] = key + pad + button.pad;
      }
      bindings[name + "X Axis"] = pad + "LStickX" + (i == 1 ? ", Left to Right" : i == 2 ? ", F to H" : "");
      bindings[name + "Y Axis"] = "-" + pad + "LStickY" + (i == 1 ? ", Down to Up" : i == 2 ? ", G to T" : "");
    }
    return bindings;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("recompiler", "Recompiler",
                      "Translates the programs of the console's main processor into this computer's own instructions, "
                      "which is faster. What the console does stays the same.",
                      true);
      schema.add_bool(
          "drawing_aside", "More processors for the drawing",
          "Draws the picture on up to four more of this computer's processors while the console runs on, which "
          "is faster. The picture and what the console does stay exactly the same. It needs a computer with "
          "four processors or more; with fewer, the setting changes nothing.",
          true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kNtsc, "Nintendo 64 NTSC PIF", false, {{"b7a0070cbe4b9bcaa08ec0b76b8c4955b2ae535a", 1984, "pif.ntsc.rom"}}},
        {kPal, "Nintendo 64 PAL PIF", false, {{"15c23c3b671a8828302603f30c81d464b24a7fb1", 1984, "pif.pal.rom"}}}};
    return kFirmware;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    const auto id = params.sync_settings.get_string("model");
    for (const auto& model : kModels) {
      if (model.id == id) {
        return std::make_unique<Console>(model, params);
      }
    }
    return std::make_unique<Console>(kModels[0], params);
  }
};

} // namespace n64

const emu::CoreFactory& n64_factory() {
  static const n64::Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
