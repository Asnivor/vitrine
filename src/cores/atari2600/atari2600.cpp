// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Atari's 2600 of 1977: a 6507, a TIA that makes the picture a line at a time as the program tells it, and a 6532 with
// 128 bytes of RAM, which is all there is besides the cartridge. See docs/atari2600.md.

#include "cores/atari2600/atari2600.h"

#include "common/hash.h"
#include "cores/atari2600/cartridge.h"
#include "cores/atari2600/controllers.h"
#include "cores/atari2600/palettes.h"
#include "cores/atari2600/recognise.h"
#include "cores/atari2600/supercharger_tape.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mos6530/mos6530.h"
#include "devices/video/tia/tia.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using namespace vitrine::cores::atari2600;
using devices::Tia;

// The clock here is the TIA's: a colour clock, which is a dot. The CPU has a third of it.
constexpr int kDotsPerCycle = 3;
constexpr int kWidth = Tia::kDots;

struct Television {
  int clock_hz;
  int lines;      // of a frame, as the games are asked to make it
  int first_line; // after the vertical sync, of those that a set shows
  int shown;      // and how many
  int most_lines; // when the set gives up waiting for a sync
  int width;      // of the picture at the shape a set gives it, in lines of half height
  const Palette* palette;
};
// The picture is 160 of a line's 228 clocks: 44.7 us of the 52.7 that an NTSC set shows, 45.1 of PAL's 52.
constexpr Television kNtsc = {3'579'545, 262, 17, 240, 320, 549, &kNtscPalette};
constexpr Television kPal = {3'546'894, 312, 21, 288, 370, 665, &kPalPalette};
constexpr Television kSecam = {3'546'894, 312, 21, 288, 370, 665, &kSecamPalette};

struct Model {
  std::string_view value;
  std::string_view name;
  const Television* television;
};
constexpr std::array<Model, 4> kModels = {{{"vcs", "Atari 2600", &kNtsc},
                                           {"jr", "Atari 2600 Jr.", &kNtsc},
                                           {"vcspal", "Atari 2600 (PAL)", &kPal},
                                           {"vcssecam", "Atari 2600 (SECAM)", &kSecam}}};

const Model& find_model(std::string_view value) {
  const auto model = std::ranges::find(kModels, value, &Model::value);
  return model != kModels.end() ? *model : kModels.front();
}

struct RevisionName {
  Tia::Revision revision;
  const char* value;
  const char* label;
};
constexpr RevisionName kRevisions[] = {
    {Tia::Revision::Standard, "standard", "Most consoles"},
    {Tia::Revision::LightSixer, "sixer", "Some six-switch ones: late RESxx after HMOVE"},
    {Tia::Revision::JuniorMissile, "junior", "Some Juniors: the same, for missiles"},
    {Tia::Revision::KoolAidMan, "koolaid", "Fault in Kool-Aid Man (players)"},
    {Tia::Revision::CosmicArk, "cosmic", "Fault in Cosmic Ark (no stars)"},
    {Tia::Revision::FlashMenu, "menu", "Fault in the Harmony's menu"},
    {Tia::Revision::Pesco, "pesco", "Fault in Pesco (playfield)"},
    {Tia::Revision::QuickStep, "quickstep", "Fault in Quick Step! (playfield's colour)"},
    {Tia::Revision::Indy500, "indy", "Fault in Indy 500 (background's colour)"},
    {Tia::Revision::HeMan, "heman", "Fault in He-Man (delayed players)"},
    {Tia::Revision::Matchie, "matchie", "Fault in Matchie (score's colours)"},
};

struct ControllerName {
  Controller controller;
  const char* value;
  const char* label;
};
constexpr ControllerName kControllers[] = {
    {Controller::Joystick, "joystick", "Joystick"},
    {Controller::Paddles, "paddles", "Paddles"},
    {Controller::Keypad, "keypad", "Keypad"},
    {Controller::Driving, "driving", "Driving controller"},
    {Controller::Genesis, "genesis", "Genesis pad"},
    {Controller::BoosterGrip, "booster", "Booster grip"},
    {Controller::TrakBall, "trakball", "Trak-ball"},
    {Controller::AtariMouse, "stmouse", "Atari ST mouse"},
    {Controller::AmigaMouse, "amigamouse", "Amiga mouse"},
    {Controller::MindLink, "mindlink", "MindLink headband"},
    {Controller::QuadTari, "quadtari", "QuadTari (two joysticks)"},
    {Controller::SaveKey, "savekey", "SaveKey or AtariVox (keeps scores)"},
};
constexpr std::array<const char*, 2> kPortKeys = {"left", "right"};

// A ball or a mouse that is chosen gets the host's mouse; one that a game is known by is moved by the stick, as a
// click on the picture would else take the pointer from every game.
std::array<bool, 2> chosen_mice(const SettingsValues& settings) {
  const auto chosen = [&](const char* port) {
    const std::string value = settings.get_string(port);
    return value == "trakball" || value == "stmouse" || value == "amigamouse";
  };
  return {chosen(kPortKeys[0]), chosen(kPortKeys[1])};
}

class Atari2600 final : public MachineBase, private OnScreenKeyboard, private SaveRam {
public:
  Atari2600(const CoreCreateParams& params, const Model& model)
      : MachineBase(std::string(model.name), model.television->clock_hz, Tia::kLineClocks * model.television->lines),
        television_(*model.television), secam_(model.television == &kSecam), message_(params.message),
        controllers_(controller_, chosen_mice(params.sync_settings)), cpu_(*this, devices::M6502Variant::Nmos6502),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"a26", "bin", "rom", "wav", "flac"}, false},
            [this](std::span<const std::uint8_t> file, const std::string&) {
              static_cast<void>(recognise(is_recording(file) ? played(file) : file));
            },
            [this](std::span<const std::uint8_t> file, const std::string&, bool restored) {
              insert(is_recording(file) ? played(file) : file, restored);
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_domain_([this](std::uint16_t address) { return peek(address); },
                    [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    choose(params.sync_settings);
    no_cartridge_.fill(0xFF);
    picture_.assign(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(television_.shown), kBlackPixel);
    cartridge_.lend_console_ram(ram_);
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_domain_);
    add_domain(rom_domain_);
    add_domain(cartridge_ram_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<SaveRam>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    controllers_.sample(input);
    if (controllers_.move_switches(switches_)) {
      tell_switches();
    }
    update_inputs();
    frame_over_ = false;
    while (!frame_over_) {
      run_cycle();
    }
    controllers_.end_frame(frame_cycle_);
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override {
    return {picture_.data(), kWidth, television_.shown, kWidth, television_.width, 2 * television_.shown, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kLoudest = 16'000;
    amplitude_ = static_cast<int>(settings.get_int("volume")) * kLoudest / 100;
    constexpr double kTenths = 10.0;
    colours_ = television_.palette == &kNtscPalette
                   ? trimmed(kNtscPalette, static_cast<double>(settings.get_int("trimmer")) / kTenths)
                   : *television_.palette;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cartridge_slot_.sync_state(archive); // first: what is in it is no part of the cartridge's own state
    archive.section("atari2600", 2, [&] {
      archive.sync("chance", chance_);
      archive.sync_array("ram", std::span(ram_));
      archive.sync("bus", bus_);
      archive.sync("line", line_);
      archive.sync("frame_lines", frame_lines_);
      archive.sync("syncing", syncing_);
      archive.sync("level", level_);
      archive.sync("select", switches_.select);
      archive.sync("left_expert", switches_.expert[0]);
      archive.sync("right_expert", switches_.expert[1]);
      archive.sync("colour", switches_.colour);
      archive.sync_array("picture", std::span(picture_));
      cpu_.sync_state(archive);
      tia_.sync_state(archive);
      riot_.sync_state(archive, "riot");
      cartridge_.sync_state(archive);
      controllers_.sync_state(archive);
    });
    if (archive.is_reading()) {
      line_ = std::clamp(line_, 0, television_.most_lines);
      show_rom();
    }
  }

  // ---- the 6507's bus, which has thirteen lines ----
  std::uint8_t read(std::uint16_t address) {
    address &= kBusMask;
    if ((address & kCartridge) != 0) {
      bus_ = cartridge_.read(address, bus_);
      return bus_;
    }
    if ((address & kNotTia) == 0) {
      polled_ = polled_ || (address & 0x08) != 0;
      bus_ = static_cast<std::uint8_t>(tia_.read(static_cast<std::uint8_t>(address & 0x0F)) | (bus_ & kOpenBits));
    } else if ((address & kNotRam) == 0) {
      debug_.ram_access(address, false);
      bus_ = ram_[address & kRamMask];
    } else {
      polled_ = polled_ || (address & 0x05) == 0; // the ports, not their directions or the timer
      if (controllers_.turning()) {
        update_inputs();
      }
      bus_ = riot_.read(static_cast<std::uint8_t>(address & 0x1F));
    }
    cartridge_.watch(address, bus_, false);
    return bus_;
  }

  void write(std::uint16_t address, std::uint8_t value) {
    address &= kBusMask;
    bus_ = value;
    if ((address & kCartridge) != 0) {
      cartridge_.write(address, value);
      return;
    }
    if ((address & kNotTia) == 0) {
      tia_.write(static_cast<std::uint8_t>(address & 0x3F), value);
      if ((address & 0x3F) == kVblank) {
        update_inputs(); // a QuadTari shows its other joysticks
      }
    } else if ((address & kNotRam) == 0) {
      debug_.ram_access(address, true);
      ram_[address & kRamMask] = value;
    } else {
      riot_.write(static_cast<std::uint8_t>(address & 0x1F), value);
      if ((address & kNotPortA) == 0) {
        controllers_.drive(riot_.port_a(), (address & 1) == 0);
      }
      update_inputs(); // a keypad's rows hang on the outputs
    }
    cartridge_.watch(address, value, true);
  }

private:
  using Cpu = devices::M6502<Atari2600>;

  static constexpr std::uint16_t kBusMask = 0x1FFF;
  static constexpr std::uint16_t kCartridge = 0x1000;
  static constexpr std::uint16_t kNotTia = 0x0080;
  static constexpr std::uint16_t kNotRam = 0x0200;
  static constexpr std::uint16_t kRamMask = 0x7F;
  static constexpr std::uint16_t kVblank = 0x01;
  static constexpr std::uint16_t kNotPortA = 0x06; // of the 6532's registers: port B, or the timer
  static constexpr std::uint8_t kOpenBits = 0x3F;  // which the TIA doesn't drive
  static constexpr std::uint32_t kBlackPixel = 0xFF000000u;

  void choose(const SettingsValues& settings) {
    const auto pick = [&](const char* key) { return settings.get_string(key); };
    for (const RevisionName& revision : kRevisions) {
      if (pick("tia") == revision.value) {
        tia_.set_revision(revision.revision);
      }
    }
    for (const KindInfo& info : kinds()) {
      if (pick("cartridge") == info.name) {
        wanted_kind_ = info.kind;
      }
    }
    for (std::size_t port = 0; port < kPortKeys.size(); ++port) {
      for (const ControllerName& controller : kControllers) {
        if (pick(kPortKeys[port]) == controller.value) {
          wanted_controllers_[port] = controller.controller;
        }
      }
    }
    switches_.expert = {settings.get_bool("left_expert"), settings.get_bool("right_expert")};
    switches_.colour = settings.get_bool("colour");
    constexpr std::uint32_t kSpread = 0x9E3779B1; // odd, so that no number gives 0 but 0
    chance_ = static_cast<std::uint32_t>(settings.get_int("chance")) * kSpread;
    plug({});
  }

  // ---- the cartridge ----
  // What is on a recording for the Supercharger. The last one is kept, as reading it takes a moment.
  [[nodiscard]] std::span<const std::uint8_t> played(std::span<const std::uint8_t> recording) {
    const std::uint64_t hash = fnv1a64(std::as_bytes(recording));
    if (tape_.empty() || hash != tape_hash_) {
      tape_ = read_supercharger_tape({recording.begin(), recording.end()});
      tape_hash_ = hash;
    }
    return tape_;
  }
  void insert(std::span<const std::uint8_t> image, bool restored) {
    if (image.empty()) {
      cartridge_.eject();
      plug({});
    } else {
      const Recognised found = recognise(image);
      cartridge_.insert(image, wanted_kind_.value_or(found.kind), wanted_kind_ ? 1 : found.games);
      plug(found);
    }
    show_rom();
    if (!restored) {
      power_on(); // the cartridge is changed with the console off
    }
  }
  void plug(const Recognised& found) {
    controllers_.plug(
        {wanted_controllers_[0].value_or(found.controllers[0]), wanted_controllers_[1].value_or(found.controllers[1])},
        found.swap_ports, found.swap_paddles);
  }
  void show_rom() {
    rom_domain_.rebind(cartridge_.inserted() ? cartridge_.rom() : std::span<std::uint8_t>(no_cartridge_));
  }

  // ---- power and the switches ----
  void power_on() override {
    ram_.fill(0);
    if (chance_ != 0) {
      for (std::uint8_t& byte : ram_) { // xorshift, which goes on from one power-on to the next
        chance_ ^= chance_ << 13;
        chance_ ^= chance_ >> 17;
        chance_ ^= chance_ << 5;
        byte = static_cast<std::uint8_t>(chance_ >> 24);
      }
    }
    bus_ = 0xFF;
    cpu_.power_on();
    tia_.reset();
    riot_.reset();
    cartridge_.power_on();
    show_rom(); // a cartridge of several games shows its next
    update_inputs();
    line_ = 0;
    syncing_ = false;
    frame_lines_ = 0;
  }
  // Reset is a switch like the others, which the program reads; the 6507 has no other reset than its power.
  void reset_line() override {}

  void tell_switches() const {
    if (!message_) {
      return;
    }
    const auto expert = [](bool on) { return on ? std::string("A") : std::string("B"); };
    message_("Difficulty: left " + expert(switches_.expert[0]) + ", right " + expert(switches_.expert[1]) + ". " +
             (switches_.colour ? "Colour." : "Black and white."));
  }

  // The pins of both ports, and the console's switches.
  void update_inputs() {
    const std::uint8_t driven = riot_.port_a();
    controllers_.follow(frame_cycle_, tia_.dumped());
    riot_.set_port_a(controllers_.port_a(driven));
    for (std::size_t port = 0; port < Controllers::kPorts; ++port) {
      tia_.set_trigger(port, controllers_.trigger(port, driven));
    }
    for (std::size_t pot = 0; pot < Tia::kPots; ++pot) {
      tia_.set_pot(pot, controllers_.pot(pot, driven));
    }
    constexpr unsigned kReset = 0x01;
    constexpr unsigned kSelect = 0x02;
    constexpr unsigned kColour = 0x08;
    constexpr unsigned kLeftExpert = 0x40;
    constexpr unsigned kRightExpert = 0x80;
    unsigned pins = 0xFFu & ~(kLeftExpert | kRightExpert);
    pins &= reset_held_ ? ~kReset : ~0u;
    pins &= switches_.select ? ~kSelect : ~0u;
    pins &= switches_.colour && !secam_ ? ~0u : ~kColour; // a SECAM console has it tied to black and white
    pins |= switches_.expert[0] ? kLeftExpert : 0u;
    pins |= switches_.expert[1] ? kRightExpert : 0u;
    riot_.set_port_b(static_cast<std::uint8_t>(pins));
  }

  // ---- the clock ----
  // A cycle of the CPU's: three dots, and then its access. WSYNC holds it by RDY, which it looks at before them.
  void run_cycle() {
    cpu_.set_rdy(tia_.waiting());
    for (int dot = 0; dot < kDotsPerCycle; ++dot) {
      if (tia_.tick()) {
        end_line();
      }
    }
    advance_clock(kDotsPerCycle);
    riot_.tick();
    cartridge_.tick();
    debug_.tick();
    if (const int level = tia_.sound() * amplitude_ / 32'768; level != level_) {
      synth_.add_delta(static_cast<std::uint32_t>(frame_cycle_ - 1), level - level_, level - level_);
      level_ = level;
    }
  }

  // The set begins its picture anew with the sync, and by itself when none comes for too long.
  void end_line() {
    const int row = line_ - television_.first_line;
    ++frame_lines_;
    if (tia_.vsync()) {
      frame_over_ = !syncing_;
      syncing_ = true;
    } else if (syncing_) {
      syncing_ = false;
      line_ = 0;
      return;
    } else {
      if (row >= 0 && row < television_.shown) {
        std::uint32_t* pixels = picture_.data() + static_cast<std::ptrdiff_t>(row) * kWidth;
        for (const std::uint8_t colour : tia_.line()) {
          *pixels++ = colours_[colour >> 1];
        }
      }
      ++line_;
    }
    if (frame_lines_ >= television_.most_lines) {
      frame_over_ = true;
      line_ = 0;
    }
    if (frame_over_) {
      frame_lines_ = 0;
      // What a short frame didn't reach
      const int drawn = std::clamp(line_ - television_.first_line, 0, television_.shown);
      if (line_ != 0) {
        std::fill(picture_.begin() + static_cast<std::ptrdiff_t>(drawn) * kWidth, picture_.end(), kBlackPixel);
      }
    }
  }

  // ---- the debugger's view ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    address &= kBusMask;
    if ((address & kCartridge) != 0) {
      return cartridge_.peek(address);
    }
    if ((address & kNotTia) == 0) {
      return tia_.peek(static_cast<std::uint8_t>(address & 0x0F));
    }
    return (address & kNotRam) == 0 ? ram_[address & kRamMask] : riot_.peek(static_cast<std::uint8_t>(address & 0x1F));
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    address &= kBusMask;
    if ((address & (kCartridge | kNotTia | kNotRam)) == kNotTia) {
      ram_[address & kRamMask] = value;
    }
  }

  // ---- emu::SaveRam: the SaveKey's ----
  [[nodiscard]] std::string save_ram_name() const override { return "Atari2600-savekey"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return controllers_.save_ram(); }
  void load_save_ram(std::span<const std::uint8_t> data) override { controllers_.load_save_ram(data); }

  // ---- emu::OnScreenKeyboard: the console's switches and the keypads ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return controllers_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"atari2600"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> lit;
    if (switches_.expert[0]) {
      lit.emplace_back("Toggle Left Difficulty");
    }
    if (switches_.expert[1]) {
      lit.emplace_back("Toggle Right Difficulty");
    }
    if (!switches_.colour) {
      lit.emplace_back("Toggle Colour");
    }
    return lit;
  }

  const Television& television_;
  Palette colours_{};
  const bool secam_;
  MessageSink message_;
  std::optional<Kind> wanted_kind_;
  std::array<std::optional<Controller>, 2> wanted_controllers_{};

  Controllers controllers_;
  Switches switches_;
  Cpu cpu_;
  Tia tia_;
  devices::Mos6530 riot_{devices::Mos6530::Part::Riot6532};
  Cartridge cartridge_;
  std::array<std::uint8_t, 128> ram_{};
  std::uint32_t chance_ = 0; // what fills it at power-on; 0: it is cleared
  std::array<std::uint8_t, 4096> no_cartridge_{};
  std::uint8_t bus_ = 0xFF; // what the data lines had last

  std::vector<std::uint32_t> picture_;
  int line_ = 0;        // since the vertical sync
  int frame_lines_ = 0; // since the last frame ended
  bool syncing_ = false;
  bool frame_over_ = false;
  int amplitude_ = 0;
  int level_ = 0;

  std::vector<std::uint8_t> tape_; // read from the recording with this hash (not state)
  std::uint64_t tape_hash_ = 0;
  SlotBay bay_;
  ImageSlot cartridge_slot_;
  M6502Debug<Cpu> debug_;
  BusDomain bus_domain_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain rom_domain_{"Cartridge", std::span<std::uint8_t>(no_cartridge_), false};
  ByteSpanDomain cartridge_ram_domain_{"Cartridge RAM", cartridge_.ram()};
};

class Atari2600Factory final : public CoreFactory {
public:
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"atari2600",
                                "",
                                "Atari 2600",
                                "Atari 2600 Video Computer System",
                                "Vitrine contributors",
                                "Atari's Video Computer System, which made cartridges the way to play at home, and its "
                                "small successor.",
                                "Atari",
                                1977};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"vcs|jr", "MOS 6507, 1.19 MHz", "Atari TIA, 160 dots a line, 128 colours",
                                             "TIA, 2 voices", "128 bytes", "cartridge"},
                                            {"vcspal", "MOS 6507, 1.18 MHz", "Atari TIA, 160 dots a line, 104 colours",
                                             "TIA, 2 voices", "128 bytes", "cartridge"},
                                            {"vcssecam", "MOS 6507, 1.18 MHz", "Atari TIA, 160 dots a line, 8 colours",
                                             "TIA, 2 voices", "128 bytes", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum(
          "model", "Model",
          "The console. A game wants the one of its own country: with another its colours are wrong and its "
          "speed may be.",
          "vcs",
          {{"vcs", "Atari 2600"},
           {"jr", "Atari 2600 Jr."},
           {"vcspal", "Atari 2600 (PAL)"},
           {"vcssecam", "Atari 2600 (SECAM)"}});
      std::vector<SettingOption> controllers = {{"auto", "What the game wants"}};
      for (const ControllerName& controller : kControllers) {
        controllers.push_back({controller.value, controller.label});
      }
      schema.add_enum("left", "Left controller", "What is in the left port.", "auto", controllers);
      schema.add_enum("right", "Right controller", "What is in the right port.", "auto", controllers);
      schema.add_bool("left_expert", "Left difficulty A",
                      "Where the switch stands at the start: A is for experts in most games.", false);
      schema.add_bool("right_expert", "Right difficulty A", "The same for the right-hand player.", false);
      schema.add_bool("colour", "Colour", "Where the TV type switch stands at the start.", true);
      std::vector<SettingOption> cartridges = {{"auto", "Found out from the image"}};
      for (const KindInfo& kind : kinds()) {
        cartridges.push_back({std::string(kind.name), std::string(kind.label)});
      }
      schema.add_enum("cartridge", "Cartridge type",
                      "How the cartridge switches its banks. Choose one when a game doesn't run.", "auto", cartridges);
      schema.add_int("chance", "Memory at power-on",
                     "0 clears it. Any other number fills it by chance, as on the console, and differently for each "
                     "number. A few games take their chance from it.",
                     0, 0, 65'535);
      std::vector<SettingOption> revisions;
      for (const RevisionName& revision : kRevisions) {
        revisions.push_back({revision.value, revision.label});
      }
      schema.add_enum("tia", "TIA",
                      "Makes of the picture chip with faults that a few games show, by the game known for each.",
                      "standard", revisions);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The television's.", 75, 0, 100);
      schema.add_int("trimmer", "Colour trimmer",
                     "The screw in an American console that sets its colours, in tenths of a degree for each hue. 0 is "
                     "as it left the factory.",
                     0, -50, 50);
      return schema;
    }();
    return kSettings;
  }

  std::map<std::string, std::string> default_bindings() const override { return Controllers::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Atari2600>(params, find_model(params.sync_settings.get_string("model")));
  }
};

} // namespace

const emu::CoreFactory& atari2600_factory() {
  static const Atari2600Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
