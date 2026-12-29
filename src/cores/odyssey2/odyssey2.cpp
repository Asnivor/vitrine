// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Wilbert Pol, hap (BSD-3-Clause)
// Derived from: MAME @ db241df3f0 src/mame/philips/odyssey2.cpp, src/devices/bus/odyssey2/voice.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors. Vitrine's own machine, with the two chips' pictures mixed dot
// by dot as they are drawn.

// The Magnavox Odyssey 2, which Philips sold as the Videopac G7000, and its successor the Videopac+ G7400: an 8048 with
// 1K of ROM and 64 bytes inside it, 128 bytes more, and an 8244 for the picture and the sound. The Videopac+ has a
// second picture chip behind the first, the EF9340 and EF9341, and an 8243 whose ports say which colours let it
// through.
//
//   program  000h  the 8048's own ROM
//            400h  the cartridge: 2K at a time, and 1K of it again at C00h
//   data     00h-7Fh with P14 low   the RAM
//            00h-FFh with P13 low   the 8244
//            by A0 to A2 with P15 low  the EF9341
//            80h-FFh with P14 low   what a cartridge or a module has
//
// See docs/odyssey2.md.

#include "cores/odyssey2/odyssey2.h"

#include "cores/odyssey2/cartridge.h"
#include "cores/odyssey2/computer.h"
#include "cores/odyssey2/controls.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/mcs48_debug.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "devices/sound/sp0256/sp0256_clocked.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/ef9340/ef9340.h"
#include "devices/video/i8244/i8244.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using namespace vitrine::cores::odyssey2;
using devices::Ef9340;
using devices::I8244;

constexpr std::size_t kBiosSize = Cartridge::kBios;
constexpr std::size_t kRamSize = 0x80;
constexpr std::size_t kInternalRam = 0x40;
constexpr std::size_t kModuleRom = 0x800; // the console's side of a module

// The clock is the 8244's dot, of which two make a colour clock. The CPU's cycle is so many of them.
struct ModelFacts {
  const char* id;
  const char* name;
  const char* bios;
  const char* bios_sha1;
  I8244::Kind kind;
  int dot_hz;
  int cycle_dots; // a fraction: dots in ...
  int per_cycles; // ... so many cycles
  Keys keys;
  int overlay_line; // where the second picture begins; -1: there is none
};
constexpr std::array<ModelFacts, 6> kModels = {{
    {"odyssey2", "Magnavox Odyssey 2", "odyssey2.bios", "b2e1955d957a475de2411770452eff4ea19f4cee", I8244::Kind::Ntsc,
     7'159'090, 20, 1, Keys::Flat, -1},
    {"g7000", "Philips Videopac G7000", "odyssey2.bios", "b2e1955d957a475de2411770452eff4ea19f4cee", I8244::Kind::Pal,
     7'093'790, 18, 1, Keys::Flat, -1},
    {"c52", "Philips Videopac C52", "odyssey2.bios_c52", "a6120aed50831c9c0d95dbdf707820f601d9452e", I8244::Kind::Pal,
     7'124'800, 18, 1, Keys::Flat, -1},
    // an 8048 at 5.911 MHz beside a picture of 8.867 MHz, or in the Jopac of 3.5625 MHz
    {"g7400", "Philips Videopac+ G7400", "odyssey2.bios_g7400", "5130243429b40b01a14e1304d0394b8459a6fbae",
     I8244::Kind::Pal, 7'093'600, 106'404, 5'911, Keys::Plus, 5},
    {"jo7400", "Brandt Jopac JO7400", "odyssey2.bios_jo7400", "54b8d2c1317628de51a85fc1c424423a986775e4",
     I8244::Kind::Pal, 7'125'000, 106'875, 5'911, Keys::Plus, 5},
    {"odyssey3", "Magnavox Odyssey 3 Command Center", "odyssey2.bios_odyssey3",
     "0a38c5f2cea929d2fe0a23e5e1a60de9155815dc", I8244::Kind::Ntsc, 7'159'090, 20, 1, Keys::Odyssey3, 15},
}};

const ModelFacts& facts_of(const SettingsValues& sync) {
  const std::string id(sync.get_string("model"));
  for (const ModelFacts& facts : kModels) {
    if (id == facts.id) {
      return facts;
    }
  }
  throw std::runtime_error("Odyssey 2: no such model: " + id);
}

// Red 1, green 2, blue 4 and bright 8: what a television made of the modulator's signal, as MAME has it from a real
// Videopac, and the plain RGB of the Jopac's socket.
constexpr std::array<std::uint32_t, 16> kTelevision = {
    0xFF000000u, 0xFF790000u, 0xFF006D07u, 0xFF77670Bu, 0xFF1A37BEu, 0xFF94309Fu, 0xFF2AAABEu, 0xFFCECECEu,
    0xFF676767u, 0xFFC75151u, 0xFF56C469u, 0xFFC6B86Au, 0xFF5C80F6u, 0xFFDC84E8u, 0xFF77E6EBu, 0xFFFFFFFFu};
constexpr std::array<std::uint32_t, 16> kRgb = {
    0xFF000000u, 0xFFB60000u, 0xFF00B600u, 0xFFB6B600u, 0xFF0000B6u, 0xFFB600B6u, 0xFF00B6B6u, 0xFFB6B6B6u,
    0xFF494949u, 0xFFFF4949u, 0xFF49FF49u, 0xFFFFFF49u, 0xFF4949FFu, 0xFFFF49FFu, 0xFF49FFFFu, 0xFFFFFFFFu};
constexpr std::uint8_t kBright = 8;

// Where the second picture is in the first.
constexpr int kOverlayLeft = 15;
constexpr int kOverlayLines = 250;

// ---- The Voice ----
constexpr int kVoiceHz = 3'120'000;
constexpr std::size_t kVoiceSpace = 0x10000;
constexpr std::size_t kVoiceOwn = 0x1000;           // the SP0256B-019's
constexpr std::size_t kVoiceWords = 0x4000;         // the module's
constexpr std::size_t kVoiceCartridge = 0x8000;     // a cartridge's
constexpr std::uint32_t kSpellbinder = 0x1B9F2F16u; // Sid the Spellbinder, the one cartridge with words of its own

struct Firmware {
  const char* id;
  const char* name;
  std::size_t size;
  const char* sha1;
};
constexpr std::array<Firmware, 8> kParts = {{
    {"odyssey2.charset", "Videopac+ EF9340 character set", Ef9340::kCharacterRom,
     "f8e3892234da6626eb4302e171179ada5a51fca8"},
    {"odyssey2.voice", "The Voice's SP0256B-019", 0x800, "49f5326ad45392dc96c89d1d4e089a20bd21e609"},
    {"odyssey2.voice_words", "The Voice's speech ROM (SPR128-003)", 0x4000, "0f31f46bc02e9272885779a6dd7102c78b18895b"},
    {"odyssey2.voice_sid", "Sid the Spellbinder's speech ROM (SPR128-004)", 0x4000,
     "37f33d79ffd1739d7c2f226b010a1eac28d74ca0"},
    {"odyssey2.chess", "Chess module C7010, the console's side", kModuleRom,
     "7162359313f66fe759bdd8a34755a5f62f3cadfb"},
    {"odyssey2.chess_nsc800", "Chess module C7010, the NSC800's ROM", 0x2000,
     "fff3e6449a0e82e8e4ff45e5830c98fc38a8848e"},
    {"odyssey2.c7420", "Home Computer Module C7420, the console's side", kModuleRom,
     "60dfc1eea93c25f30d25e549f32f837e22735224"},
    {"odyssey2.c7420_basic", "Home Computer Module C7420, Microsoft BASIC", 0x4000,
     "24c334ba4321f3dd30ac659d35e43f74283ad93b"},
}};

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Home Computer Module's tapes are WAV or CSW recordings.");
}

class Odyssey2;

struct Link {
  Odyssey2* machine_;
  std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value);
  std::uint8_t bus_in();
  void bus_out(std::uint8_t value);
  bool t0();
  bool t1();
  bool irq();
  void prog(bool level);
  std::uint8_t external_in(std::uint8_t address);
  void external_out(std::uint8_t address, std::uint8_t value);
};

class Odyssey2 final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::Mcs48<Link>;
  friend Link;

public:
  Odyssey2(const CoreCreateParams& params, const ModelFacts& facts)
      : MachineBase(facts.name, facts.dot_hz, facts.kind == I8244::Kind::Pal ? kPalFrame : kNtscFrame), facts_(facts),
        shares_sticks_(params.sync_settings.get_string("sticks") == "shared"),
        plus_setting_(params.sync_settings.get_string("cartridge")), keys_(controller_, key_rows(facts.keys)),
        reset_key_(keys_.key_index(kResetKey)), sticks_(controller_), cpu_(Link{this}, {}, kInternalRam),
        vdc_(facts.kind), cartridge_slot_(
                              {"cartridge", "Cartridge", {"bin", "rom"}, false},
                              [](std::span<const std::uint8_t> image, const std::string&) { Cartridge::check(image); },
                              [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                                insert(image, restored);
                              }),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return cartridge_.program()[address]; }) {
    picture_.assign(static_cast<std::size_t>(I8244::kWidth) * I8244::kHeight, kTelevision[0]);
    cartridge_.set_bios(rom(params, facts.bios, kBiosSize));
    if (facts.overlay_line >= 0) {
      overlay_.emplace(rom(params, "odyssey2.charset", Ef9340::kCharacterRom));
    }
    add_module(params);
    add_power_buttons();

    add_domain(ram_domain_);
    add_domain(internal_domain_);
    add_domain(vdc_domain_);
    if (overlay_) {
      overlay_domains_ = {ByteSpanDomain("EF9340 characters", overlay_->characters()),
                          ByteSpanDomain("EF9340 attributes", overlay_->attributes()),
                          ByteSpanDomain("EF9340 shapes", overlay_->shapes())};
      for (ByteSpanDomain& domain : overlay_domains_) {
        add_domain(domain);
      }
    }
    if (computer_) {
      computer_domain_.rebind(computer_->ram());
      add_domain(computer_domain_);
    }
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keys_.sample(input);
    sticks_.sample(input, shares_sticks_);
    if (cassette_) {
      cassette_->sample(input);
    }
    const bool pressed = keys_.pressed(reset_key_);
    if (pressed && !reset_key_held_) {
      reset_line();
    }
    reset_key_held_ = pressed;
    while (frame_cycle_ < frame_cycles_) {
      owed_ += reset_held_ || reset_key_held_ ? 1 : step();
      run_cycles(std::max(owed_, 0));
    }
    if (voice_) {
      voice_->end_frame(frame_cycles_, synth_);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    // 12.27 MHz would make its dots square, or 14.75 MHz
    constexpr int kNtscWidth = 617;
    constexpr int kPalWidth = 749;
    return {picture_.data(),
            I8244::kWidth,
            I8244::kHeight,
            I8244::kWidth,
            facts_.kind == I8244::Kind::Pal ? kPalWidth : kNtscWidth,
            2 * I8244::kHeight,
            1};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kLoudest = 12'000;
    amplitude_ = static_cast<int>(settings.get_int("volume")) * kLoudest / 100;
    colours_ = settings.get_string("colours") == "rgb" ? &kRgb : &kTelevision;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cartridge_slot_.sync_state(archive);
    if (cassette_) {
      cassette_->sync_state(archive);
    }
    archive.section("odyssey2", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("port1", port1_);
      archive.sync("port2", port2_);
      archive.sync("owed", owed_);
      archive.sync("dots", dots_);
      archive.sync("level", level_);
      archive.sync("reset_key_held", reset_key_held_);
      archive.sync("interrupted", interrupted_);
      archive.sync("overlay_passes", overlay_passes_);
      archive.sync("overlay_bright", overlay_bright_);
      archive.sync("expander_code", expander_code_);
      archive.sync_array("overlay_line", std::span(overlay_line_));
      archive.sync("module_clocks", module_clocks_);
      archive.sync("voice_held", voice_held_);
      archive.sync("carrier_until", carrier_until_);
      archive.sync("carrier_level", carrier_level_);
      archive.sync_array("picture", std::span(picture_));
      cpu_.sync_state(archive);
      cartridge_.sync_state(archive);
      sticks_.sync_state(archive);
      vdc_.sync_state(archive, "i8244");
      if (overlay_) {
        overlay_->sync_state(archive, "ef9340");
      }
      if (voice_) {
        voice_->sync_fields(archive);
      }
      if (computer_) {
        computer_->sync_state(archive);
      }
    });
    cpu_.set_rom(cartridge_.program());
  }

private:
  static constexpr int kPalFrame = 456 * 313;
  static constexpr int kNtscFrame = 455 * 263;

  // ---- what is in it ----
  static std::vector<std::uint8_t> rom(const CoreCreateParams& params, const std::string& id, std::size_t size) {
    auto bytes = params.firmware ? params.firmware(id) : std::nullopt;
    if (!bytes || bytes->size() != size) {
      throw std::runtime_error("The Odyssey 2 needs " + id + ": see the firmware manager.");
    }
    return std::move(*bytes);
  }

  void add_module(const CoreCreateParams& params) {
    const std::string module(params.sync_settings.get_string("module"));
    if (module == "chess" || module == "c7420") {
      const auto kind = module == "chess" ? Computer::Kind::Chess : Computer::Kind::HomeComputer;
      const std::string id = "odyssey2." + module;
      cartridge_.insert(rom(params, id, kModuleRom)); // in the only slot
      if (kind == Computer::Kind::HomeComputer) {
        cassette_.emplace(std::vector<std::string>{}, read_cassette, clock_, static_cast<double>(facts_.dot_hz));
        cassette_->add_buttons(controller_);
        cassette_->set_slot_number(bay_.attach(*cassette_));
        offer<TapeDeckStatus>(*cassette_);
        offer<DriveLight>(*cassette_);
      }
      computer_ = std::make_unique<Computer>(
          kind, rom(params, id + (kind == Computer::Kind::Chess ? "_nsc800" : "_basic"), Computer::rom_size(kind)),
          Computer::Tape{[this] { return clock_ < carrier_until_; },
                         [this](bool motor, bool level) {
                           cassette_->motor(motor);
                           cassette_->output(level);
                         }});
      module_hz_ = Computer::hz(kind);
      return;
    }
    bay_.attach(cartridge_slot_);
    if (module == "voice") {
      std::vector<std::uint8_t> space(kVoiceSpace, std::uint8_t{0});
      put_words(space, kVoiceOwn, rom(params, "odyssey2.voice", 0x800));
      put_words(space, kVoiceWords, rom(params, "odyssey2.voice_words", 0x4000));
      voice_.emplace(std::move(space), devices::Sp0256::Wiring{0, 0x7F}, kVoiceHz, facts_.dot_hz);
      const auto sid = params.firmware ? params.firmware("odyssey2.voice_sid") : std::nullopt;
      if (sid && sid->size() == 0x4000) {
        spellbinder_words_ = *sid;
      }
    }
  }
  static void put_words(std::span<std::uint8_t> space, std::size_t at, std::span<const std::uint8_t> words) {
    std::copy(words.begin(), words.end(), space.begin() + static_cast<std::ptrdiff_t>(at));
  }

  void insert(std::span<const std::uint8_t> image, bool restored) {
    cartridge_.insert(image);
    if (voice_) {
      auto words = voice_->rom().subspan(kVoiceCartridge, 0x4000);
      std::ranges::fill(words, std::uint8_t{0});
      if (cartridge_.checksum() == kSpellbinder) {
        std::copy(spellbinder_words_.begin(), spellbinder_words_.end(), words.begin());
      }
    }
    if (!restored) {
      power_on();
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    std::ranges::fill(cpu_.ram(), std::uint8_t{0});
    vdc_.reset();
    cartridge_.reset();
    sticks_.power_on();
    if (overlay_) {
      overlay_->reset();
    }
    if (voice_) {
      voice_->reset();
    }
    if (computer_) {
      computer_->power_on();
    }
    overlay_line_.fill(0);
    overlay_passes_ = 0xFF;
    overlay_bright_ = 0xFF;
    expander_code_ = 0;
    voice_held_ = false;
    owed_ = 0;
    reset_line();
  }
  void reset_line() override {
    cpu_.reset(); // and with it both ports
    interrupted_ = false;
  }

  // ---- the clock ----
  int step() {
    const std::uint16_t before = cpu_.pc();
    debug_.instruction(before, interrupted_);
    const int depth = cpu_.psw() & 7;
    const int cycles = cpu_.step();
    // a call to 3 or 7 that no instruction made
    const std::uint16_t now = cpu_.pc();
    interrupted_ = (now == 3 || now == 7) && (cpu_.psw() & 7) != depth && before != now - 1;
    return cycles;
  }
  void run_cycles(int cycles) {
    owed_ -= cycles;
    dots_ += cycles * facts_.cycle_dots;
    const int dots = dots_ / facts_.per_cycles;
    dots_ %= facts_.per_cycles;
    run_dots(dots);
  }
  void run_dots(int dots) {
    while (dots > 0) {
      const I8244::Span span = vdc_.run(dots);
      show(span);
      const int done = span.to - span.from;
      advance_clock(done);
      dots -= done;
      if (computer_) {
        run_computer(done);
      }
      put_sound();
    }
  }
  // The data memory is there in the second cycle of the instructions for it.
  void bus_cycle() { run_cycles(1); }

  void run_computer(int dots) {
    if (cassette_ && cassette_->play_down()) {
      // the module's receiver hears a tone of some 5 kHz, or doesn't
      constexpr int kHeldHz = 5'000;
      const bool level = cassette_->ear();
      if (level != carrier_level_) {
        carrier_level_ = level;
        carrier_until_ = clock_ + facts_.dot_hz / kHeldHz;
      }
    }
    module_clocks_ += static_cast<std::int64_t>(dots) * module_hz_;
    computer_->run(static_cast<int>(module_clocks_ / facts_.dot_hz));
    module_clocks_ %= facts_.dot_hz;
  }

  void put_sound() {
    const int level = vdc_.sound() * amplitude_ / I8244::kLoudest;
    if (level != level_) {
      synth_.add_delta(sound_time(), level - level_, level - level_);
      level_ = level;
    }
  }

  // ---- the picture ----
  void show(const I8244::Span& span) {
    if (overlay_ && span.from == 0) {
      begin_overlay_line(span.line);
    }
    const int to = std::min(span.to, I8244::kWidth);
    if (span.line >= I8244::kHeight || span.from >= to) {
      return;
    }
    const auto first = vdc_.line();
    const auto row = std::span(picture_).subspan(static_cast<std::size_t>(span.line) * I8244::kWidth, I8244::kWidth);
    const std::uint8_t light = (port1_ & kDim) != 0 ? std::uint8_t{0} : kBright;
    for (int x = span.from; x < to; ++x) {
      const auto dot = static_cast<std::size_t>(x);
      const std::uint8_t colour = overlay_ ? mix(x, first[dot], light) : static_cast<std::uint8_t>(first[dot] | light);
      row[dot] = (*colours_)[colour];
    }
  }
  void begin_overlay_line(int line) {
    if (line == 0) {
      overlay_->begin_field();
    }
    overlay_line_.fill(0);
    const int own = line - facts_.overlay_line;
    if (own >= 0 && own < kOverlayLines) {
      overlay_->draw_line(own, std::span(overlay_line_).subspan<kOverlayLeft, Ef9340::kWidth>());
    }
  }
  // A decoder for each chip's colours, behind which the expander's lines say what is let through. The first picture's
  // doesn't work where the second is transparent, if the cartridge says so on its pin B.
  std::uint8_t mix(int x, std::uint8_t first, std::uint8_t light) {
    const std::uint8_t second = overlay_line_[static_cast<std::size_t>(x)];
    const int hue = second & 7;
    const bool bright = (overlay_bright_ >> hue & 1) == 0;
    if (bright) {
      vdc_.external_object(x);
    }
    const bool decoded = (second & Ef9340::kSolid) != 0 || !plus_cartridge();
    if (decoded && (overlay_passes_ >> (first & 7) & 1) != 0) {
      return static_cast<std::uint8_t>(first | light);
    }
    return static_cast<std::uint8_t>(hue | (bright ? kBright : 0));
  }
  [[nodiscard]] bool plus_cartridge() const {
    return plus_setting_ == "auto" ? cartridge_.for_plus() || cassette_.has_value() : plus_setting_ == "plus";
  }

  // ---- the ports ----
  void write_port1(std::uint8_t value) {
    bus_cycle();
    port1_ = value;
    cartridge_.port1(value);
    cpu_.set_rom(cartridge_.program());
    if (computer_) {
      computer_->port1(value);
    }
  }
  void write_port2(std::uint8_t value) {
    port2_ = value;
    cartridge_.port2(value);
  }
  // The keyboard's rows go through a decoder and its columns through an encoder, whose highest number wins.
  [[nodiscard]] std::uint8_t read_port2() {
    if ((port1_ & kSelectKeys) != 0) {
      return 0xFF;
    }
    polled_ = true;
    const auto down = static_cast<std::uint8_t>(keys_.line(port2_ % kKeyLines) & 0xFF);
    constexpr int kEncoded = 5;
    return down == 0 ? std::uint8_t{0xFF} : static_cast<std::uint8_t>(std::countl_zero(down) << kEncoded | 0x0F);
  }
  [[nodiscard]] std::uint8_t read_bus() {
    const std::size_t socket = port2_ % kKeyLines;
    if ((port1_ & kSelectKeys) != 0 || socket >= Sticks::kPlayers) {
      return 0xFF;
    }
    polled_ = true;
    return static_cast<std::uint8_t>(~sticks_.closed(socket));
  }

  // The 8243: a command and a port as PROG falls, and the four bits as it rises. P4 and P5 have the second picture's
  // bright colours, P6 and P7 the first's that are let through.
  void clock_expander(bool level) {
    if (!overlay_) {
      return;
    }
    if (!level) {
      expander_code_ = port2_ & 0x0F;
      return;
    }
    const int command = expander_code_ >> 2;
    const bool high = (expander_code_ & 1) == 0;
    std::uint8_t& lines = (expander_code_ & 2) != 0 ? overlay_passes_ : overlay_bright_;
    const int shift = high ? 4 : 0;
    const int old = lines >> shift & 0x0F;
    const int value = port2_ & 0x0F;
    enum Command { kRead, kWrite, kOr, kAnd };
    const int now = command == kWrite ? value : command == kOr ? old | value : command == kAnd ? old & value : 0x0F;
    lines = static_cast<std::uint8_t>((lines & ~(0x0F << shift)) | now << shift);
  }

  // ---- the data memory ----
  std::uint8_t read(std::uint8_t address) {
    bus_cycle();
    std::uint8_t value = 0xFF;
    if (const auto byte = cartridge_.read(address)) {
      value &= *byte;
    }
    if (computer_) {
      value &= computer_->read(address).value_or(0xFF);
    }
    if ((port1_ & kSelectRam) == 0 && address < kRamSize) {
      debug_.ram_access(address, false);
      value &= ram_[address];
    }
    if ((port1_ & (kSelectVideo | kNoWrites)) == 0) {
      value &= vdc_.read(address);
    }
    return use_overlay(address, value);
  }
  void write(std::uint8_t address, std::uint8_t value) {
    bus_cycle();
    if ((port1_ & kNoWrites) == 0) {
      cartridge_.write(address, value);
      if (computer_) {
        computer_->write(address, value);
      }
      if (voice_ && (address & 0x80) != 0 && (port1_ & kSelectRam) == 0) {
        speak(address, value);
      }
      if ((port1_ & kSelectRam) == 0 && address < kRamSize) {
        debug_.ram_access(address, true);
        ram_[address] = value;
      }
    }
    if ((port1_ & kSelectVideo) == 0) {
      vdc_.write(address, value);
      put_sound();
    }
    use_overlay(address, value);
  }
  // The EF9341 takes its direction from A2, whatever the processor does.
  std::uint8_t use_overlay(std::uint8_t address, std::uint8_t value) {
    constexpr std::uint8_t kReads = 4;
    if (!overlay_ || (port1_ & kSelectOverlay) != 0) {
      return value;
    }
    const bool command = (address & 2) != 0;
    const bool second = (address & 1) != 0;
    if ((address & kReads) != 0) {
      return static_cast<std::uint8_t>(value & overlay_->read(command, second));
    }
    overlay_->write(command, second, value);
    return value;
  }
  // The word is the address. D5 low holds the chip in reset, which the write that lets it go doesn't leave yet.
  void speak(std::uint8_t address, std::uint8_t value) {
    constexpr std::uint8_t kRuns = 0x20;
    const bool held = (value & kRuns) == 0;
    const int now = static_cast<int>(sound_time());
    if (held) {
      static_cast<void>(voice_->at(now, synth_));
      voice_->reset();
    } else if (!voice_held_) {
      voice_->write(static_cast<std::uint8_t>(address & 0x7F), now, synth_);
    }
    voice_held_ = held;
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"odyssey2"}; }

  const ModelFacts& facts_;
  const bool shares_sticks_;
  const std::string plus_setting_;
  MatrixKeyboard keys_;
  const std::size_t reset_key_;
  Sticks sticks_;
  Cpu cpu_;
  I8244 vdc_;
  std::optional<Ef9340> overlay_;
  Cartridge cartridge_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;
  std::optional<Cassette> cassette_;
  std::optional<devices::Sp0256Clocked> voice_;
  std::vector<std::uint8_t> spellbinder_words_;
  std::unique_ptr<Computer> computer_;
  int module_hz_ = 0;

  std::array<std::uint8_t, kRamSize> ram_{};
  std::uint8_t port1_ = 0xFF;
  std::uint8_t port2_ = 0xFF;
  std::int32_t owed_ = 0; // cycles that the CPU is ahead
  std::int32_t dots_ = 0; // a cycle's fraction
  std::int32_t level_ = 0;
  int amplitude_ = 0;
  bool reset_key_held_ = false;
  bool interrupted_ = false;
  std::uint8_t overlay_passes_ = 0xFF; // a bit for each colour of the first picture
  std::uint8_t overlay_bright_ = 0xFF; // low for each bright one of the second
  std::uint8_t expander_code_ = 0;
  std::array<std::uint8_t, I8244::kWidth> overlay_line_{};
  std::int64_t module_clocks_ = 0;
  bool voice_held_ = false;
  std::int64_t carrier_until_ = 0;
  bool carrier_level_ = false;
  std::vector<std::uint32_t> picture_;
  const std::array<std::uint32_t, 16>* colours_ = &kTelevision;

  Mcs48Debug<Cpu> debug_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain internal_domain_{"8048 RAM", cpu_.ram()};
  ByteSpanDomain vdc_domain_{"8244", vdc_.registers()};
  std::vector<ByteSpanDomain> overlay_domains_;
  ByteSpanDomain computer_domain_{"Module RAM", {}};
  ByteSpanDomain rom_domain_{"Cartridge", cartridge_.image(), false};
};

std::uint8_t Link::port_in(int port) { return port == 2 ? machine_->read_port2() : std::uint8_t{0xFF}; }
void Link::port_out(int port, std::uint8_t value) {
  if (port == 1) {
    machine_->write_port1(value);
  } else {
    machine_->write_port2(value);
  }
}
std::uint8_t Link::bus_in() { return machine_->read_bus(); }
void Link::bus_out(std::uint8_t /*value*/) {}
bool Link::t0() {
  Odyssey2& machine = *machine_;
  return machine.voice_ && !machine.voice_->at(static_cast<int>(machine.sound_time()), machine.synth_).load_request();
}
bool Link::t1() { return machine_->vdc_.blanking(); }
bool Link::irq() { return machine_->vdc_.interrupt(); }
void Link::prog(bool level) { machine_->clock_expander(level); }
std::uint8_t Link::external_in(std::uint8_t address) { return machine_->read(address); }
void Link::external_out(std::uint8_t address, std::uint8_t value) { machine_->write(address, value); }

class Odyssey2Factory final : public CoreFactory {
public:
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"odyssey2",
                                "",
                                "Magnavox Odyssey 2",
                                "Magnavox Odyssey 2 and Philips Videopac",
                                "Vitrine contributors",
                                "The console with a keyboard, Magnavox's Odyssey 2 in America and Philips' Videopac "
                                "in Europe, and the Videopac+ with a second picture behind the first.",
                                "Magnavox",
                                1978};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kModelParts[] = {
        {"", "Intel 8048, 1.79 MHz", "Intel 8244", "8244's tone and noise", "64 bytes in the 8048, 128 bytes",
         "cartridge"},
        {"g7000|c52", "Intel 8048, 1.97 MHz", "Intel 8245", "8245's tone and noise", "", ""},
        {"g7400|jo7400", "Intel 8048, 1.97 MHz", "Intel 8245, Thomson EF9340/EF9341", "8245's tone and noise",
         "64 bytes in the 8048, 128 bytes, 4 KB video", ""},
        {"odyssey3", "", "Intel 8244, Thomson EF9340/EF9341", "", "64 bytes in the 8048, 128 bytes, 4 KB video", ""}};
    return kModelParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const ModelFacts& facts : kModels) {
        models.push_back({facts.id, facts.name});
      }
      schema.add_enum("model", "Model",
                      "European cartridges are for the slower picture of the Videopac, and some have faults on an "
                      "Odyssey 2. Those that say Videopac+ have a second picture behind the first on a G7400.",
                      "odyssey2", models);
      schema.add_enum("module", "Module",
                      "What is in the slot besides a cartridge. The Voice speaks in the games that know it. The chess "
                      "and the Home Computer modules take the cartridge's place.",
                      "none",
                      {{"none", "None"},
                       {"voice", "The Voice"},
                       {"chess", "Chess module C7010"},
                       {"c7420", "Home Computer Module C7420 (for a Videopac+)"}});
      schema.add_enum("sticks", "Sticks", "Some games for one player listen to the left stick and others to the right.",
                      "shared",
                      {{"shared", "The first player's moves both, until the second's is used"},
                       {"apart", "Left for the first player, right for the second"}});
      schema.add_enum("cartridge", "Videopac+ cartridge",
                      "Whether a cartridge tells a Videopac+ that it uses the second picture. The cartridges that do "
                      "are known; a new one may not be.",
                      "auto", {{"auto", "By the cartridge"}, {"standard", "No"}, {"plus", "Yes"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The console's.", 75, 0, 100);
      schema.add_enum("colours", "Colours", "", "television",
                      {{"television", "On a television"}, {"rgb", "By the RGB socket"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const ModelFacts& facts : kModels) {
        if (list.empty() || list.back().id != facts.bios) {
          list.push_back(
              {facts.bios, std::string(facts.name) + " BIOS", true, {{facts.bios_sha1, kBiosSize, facts.name}}});
        }
      }
      for (const Firmware& part : kParts) {
        FirmwareRequirement wanted{part.id, part.name, false, {}};
        wanted.known_dumps.push_back({part.sha1, part.size, part.name});
        list.push_back(std::move(wanted));
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return default_controls(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Odyssey2>(params, facts_of(params.sync_settings));
  }
};

} // namespace

const CoreFactory& odyssey2_factory() {
  static const Odyssey2Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
