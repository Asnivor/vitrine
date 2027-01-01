// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/miltonbradley/vectrex.cpp, vectrex_m.cpp, vectrex_v.cpp,
// src/devices/bus/vectrex/rom.cpp (the map, the ports, the banks), copyright-holders Mathis Rosenhauer, Fabio Priuli

// The Vectrex of 1982: a console with a tube of its own, 9 inches and upright, whose beam draws lines instead of a
// picture's rows.
//
//   0000h  the cartridge; AnimAction's has 2K of RAM at 2000h
//   C800h  1K of RAM, twice
//   D000h  a 6522, to D7FFh
//   E000h  the ROM, with Mine Storm in it
//
// The 6522's port A is the converter: across, or up, a level that is kept, the beam's strength or a sound sample, as
// port B chooses. The first timer lets the beam run, the shift register lights it, and the second times the refresh.
//
// See docs/vectrex.md.

#include "cores/vectrex/vectrex.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/m6809_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/vectrex/beam.h"
#include "cores/vectrex/controls.h"
#include "cores/vectrex/imager.h"
#include "devices/cpu/m6809/m6809.h"
#include "devices/io/via6522/via6522.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/video/screen_artwork/screen_artwork.h"
#include "devices/video/vector_screen/vector_screen.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using vectrex::Beam;
using vectrex::Controls;
using vectrex::Imager;

constexpr int kClockHz = 1'500'000;
constexpr int kRefreshCycles = 30'000; // the ROM's own: 50 a second
constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kBankSize = 0x8000;
constexpr const char* kRomUs = "vectrex.rom";
constexpr const char* kRomIntl = "vectrex.rom_intl";

enum class Second : std::uint8_t { Panel, LightPen, Imager };
enum class ImagerView : std::uint8_t { Both, Left, Right, Anaglyph, Bare };

[[nodiscard]] Second find_second(const std::string& value) {
  return value == "light_pen" ? Second::LightPen : value == "imager" ? Second::Imager : Second::Panel;
}

// The games' own wheels, by the names in their first bytes, as MAME has them.
constexpr Imager::Wheel kMineStorm = {43, 53, true};
constexpr Imager::Wheel kOtherGames = {42, 85, false};

// The games that came with a coloured sheet: MAME's name for the sheet, the game's, and the letters of the title that its
// ROM shows.
struct Overlay {
  std::string_view id;
  std::string_view title;
  std::string_view letters;
};
constexpr Overlay kOverlays[] = {
    {"minestrm", "Mine Storm", "MINESTORM"},
    {"armora", "Armor Attack", "ARMORATTACK"},
    {"bedlam", "Bedlam", "BEDLAM"},
    {"berzerk", "Berzerk", "BERZERK"},
    {"blitz", "Blitz!", "BLITZ"},
    {"cchasm", "Cosmic Chasm", "COSMICCHASM"},
    {"cleanswp", "Clean Sweep", "CLEANSWEEP"},
    {"darktwr", "Dark Tower", "DARKTOWER"},
    {"fnarzod", "Fortress of Narzod", "FORTRESSOFNARZOD"},
    {"headsup", "Heads Up", "HEADSUP"},
    {"hyprchas", "HyperChase", "HYPERCHASE"},
    {"polarres", "Polar Rescue", "POLARRESCUE"},
    {"polepos", "Pole Position", "POLEPOSITION"},
    {"ripoff", "Rip-Off", "RIPOFF"},
    {"scramble", "Scramble", "SCRAMBLE"},
    {"solarq", "Solar Quest", "SOLARQUEST"},
    {"spacewar", "Space Wars", "SPACEWARS"},
    {"spike", "Spike", "SPIKE"},
    {"spinball", "Spinball", "SPINBALL"},
    {"starcas", "Star Castle", "STARCASTLE"},
    {"starhawk", "Star Hawk", "STARHAWK"},
    {"starship", "Star Ship", "STARSHIP"},
    {"startrek", "Star Trek", "STARTREK"},
    {"webwarp", "Web Warp", "WEBWARP"},
    {"webwars", "Web Wars", "WEBWARS"},
};

// A cartridge begins with a line of copyright, where its music is, and the lines of its title, each with its size and
// place before it; 80h ends a line and 0 the title. The title decides, whatever its file is called.
[[nodiscard]] std::string overlay_of(std::span<const std::uint8_t> cartridge) {
  constexpr std::uint8_t kLineEnd = 0x80;
  constexpr std::size_t kLongest = 64;
  std::string letters;
  std::size_t at = 0;
  const auto byte = [&]() -> int { return at < cartridge.size() ? cartridge[at] : -1; };
  while (byte() >= 0 && byte() != kLineEnd) {
    ++at;
  }
  at += 3;
  while (byte() > 0 && letters.size() < kLongest) {
    for (at += 4; byte() >= 0 && byte() != kLineEnd; ++at) {
      if (byte() >= 'A' && byte() <= 'Z') {
        letters.push_back(static_cast<char>(byte()));
      }
    }
    ++at;
  }
  if (letters == "MINESTORMII") { // the later one that was sent to owners of the first
    return "minestrm";
  }
  // Some have more after the title: a year, a maker, a wish
  const Overlay* best = nullptr;
  for (const Overlay& overlay : kOverlays) {
    if (letters.starts_with(overlay.letters) && (best == nullptr || overlay.letters.size() > best->letters.size())) {
      best = &overlay;
    }
  }
  return best != nullptr ? std::string(best->id) : std::string{};
}

class Console;

struct Link {
  Console* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t /*vector*/) {}
};

class Console final : public MachineBase {
  using Cpu = devices::M6809<Link>;
  friend Link;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Vectrex", kClockHz, kRefreshCycles), rom_(find_rom(params)),
        second_(find_second(params.sync_settings.get_string("second_socket"))),
        controls_(controller_, second_ == Second::LightPen), link_{this}, cpu_(link_),
        files_(params.firmware), message_(params.message),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"vec", "bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > 2 * kBankSize) {
                throw std::runtime_error("a Vectrex cartridge has at most 64K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
              plug_in(image);
              find_overlay(name);
              if (!restored) {
                power_on();
              }
            }),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_domain_([this](std::uint16_t address) { return peek(address); },
                    [this](std::uint16_t address, std::uint8_t value) {
                      if (is_ram(address)) {
                        ram_[address % kRamSize] = value;
                      }
                    }) {
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    via_.set_shift_register(true);
    sound_.set_variant(devices::Ay3891x::Variant::AY_3_8912);
    sound_.set_pan(devices::Ay3891x::Pan::Mono);
    sound_.init_variable(kClockHz, kClockHz);
    sound_.port_a_input = [this] {
      polled_ = true;
      return port_a_lines();
    };
    add_domain(ram_domain_);
    add_domain(bus_domain_);
    add_domain(cartridge_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);
    find_overlay({});
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  // A frame is a refresh: it is over when the program starts the second timer again. One that never does gets frames of
  // the usual length.
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    controls_.sample(input);
    beam_.next_pass();
    refreshed_ = false;
    const int limit = steady_ ? kLongestRefresh : kRefreshCycles;
    while (!refreshed_ && frame_cycle_ < limit) {
      cpu_.step();
    }
    steady_ = refreshed_;
    if (flags.render_video) {
      show();
    }
    const int cycles = frame_cycle_;
    sound_.end_frame(synth_, cycles);
    return end_frame(flags, cycles);
  }

  [[nodiscard]] VideoView video() const override {
    VideoView view{picture_.data(), picture_width(), screen_.height(),
                   picture_width(), picture_width(), screen_.height()};
    view.smooth = true;
    return view;
  }

  void put_settings(const SettingsValues& settings) override {
    const std::string size = settings.get_string("picture");
    const int times = size == "480" ? 1 : size == "1440" ? 3 : 2;
    screen_.set_size(devices::VectorScreen::kBaseWidth * times, kBaseHeight * times);
    screen_.set_brightness(static_cast<int>(settings.get_int("brightness")));
    screen_.set_glow(static_cast<int>(settings.get_int("glow")));
    afterglow_ = static_cast<int>(settings.get_int("afterglow"));
    overlay_shown_ = settings.get_bool("overlay");
    overlay_seen_ = static_cast<int>(settings.get_int("overlay_seen"));
    overlay_tint_ = static_cast<int>(settings.get_int("overlay_tint"));
    sheet_.reset();
    const std::string view = settings.get_string("imager_view");
    view_ = view == "left"       ? ImagerView::Left
            : view == "right"    ? ImagerView::Right
            : view == "anaglyph" ? ImagerView::Anaglyph
            : view == "bare"     ? ImagerView::Bare
                                 : ImagerView::Both;
    const int volume = static_cast<int>(settings.get_int("volume"));
    sound_.set_volume(volume);
    sample_size_ = volume * 2 / 5;
    picture_.resize(static_cast<std::size_t>(picture_width()) * static_cast<std::size_t>(screen_.height()));
    show();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cartridge_slot_.sync_state(archive);
    archive.section("vectrex", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("cartridge_ram", std::span(cartridge_ram_));
      archive.sync("up", held_.y);
      archive.sync("offset", held_.offset);
      archive.sync("strength", held_.strength);
      archive.sync("sample", sample_);
      archive.sync("sample_heard", sample_heard_);
      archive.sync("steady", steady_);
      cpu_.sync_state(archive);
      via_.sync_state(archive);
      sound_.sync_state(archive);
      beam_.sync_state(archive);
      imager_.sync_state(archive);
    });
  }

private:
  static constexpr std::size_t kRamSize = 0x400;
  static constexpr std::uint16_t kCartridgeRamBase = 0x2000;
  static constexpr std::size_t kCartridgeRamSize = 0x800;
  static constexpr int kBaseHeight = 480;
  static constexpr int kShortestRefresh = 20'000; // the timer started sooner than that times something else
  static constexpr int kLongestRefresh = 45'000;
  static constexpr std::uint8_t kFloating = 0xFF;

  [[nodiscard]] static std::vector<std::uint8_t> find_rom(const CoreCreateParams& params) {
    const bool european = params.sync_settings.get_string("model") == "mb";
    for (const char* id : {european ? kRomIntl : kRomUs, european ? kRomUs : kRomIntl}) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (rom && rom->size() == kRomSize) {
        return std::move(*rom);
      }
    }
    throw std::runtime_error("The Vectrex needs its ROM (vectrex.rom): see the firmware manager.");
  }

  // ---- the cartridge ----
  void plug_in(std::span<const std::uint8_t> image) {
    cartridge_.assign(image.begin(), image.end());
    cartridge_domain_.rebind(std::span(cartridge_));
    wheel_ = is_called("3D MINE STORM") ? kMineStorm : kOtherGames;
    has_cartridge_ram_ = is_called("ANIMACTION");
  }
  // The sheet that came with the game, by the title in its ROM, or by its file's name if the title is none we know.
  void find_overlay(const std::string& file) {
    overlay_.reset();
    sheet_.reset();
    overlay_name_ = cartridge_.empty() ? "minestrm" : overlay_of(cartridge_);
    if (!files_) {
      return;
    }
    const auto found = files_(std::string(kArtworkFile) + (overlay_name_.empty() ? "?" + file : overlay_name_));
    if (!found) {
      return;
    }
    try {
      overlay_ = std::make_unique<devices::ScreenArtwork>(*found);
    } catch (const std::exception& e) {
      if (message_) {
        message_(std::string("The overlay can't be used: ") + e.what());
      }
    }
  }
  // What the tube is seen through: nothing, where there is no overlay.
  [[nodiscard]] std::span<const devices::LightFilter> sheet() {
    if (!overlay_ || !overlay_shown_) {
      return {};
    }
    if (!sheet_ || !sheet_->fits(screen_.width(), screen_.height())) {
      std::optional<Picture> picture;
      try {
        picture = overlay_->sheet(overlay_name_, screen_.width(), screen_.height());
      } catch (const std::exception& e) {
        if (message_) {
          message_(std::string("The overlay can't be used: ") + e.what());
        }
      }
      if (!picture) { // a file that has nothing for this game
        overlay_.reset();
        return {};
      }
      sheet_.emplace(*picture, overlay_seen_, overlay_tint_);
    }
    return sheet_->filters();
  }

  // The title that the ROM shows, as a cartridge begins with it.
  [[nodiscard]] bool is_called(std::string_view title) const {
    constexpr std::size_t kTitleAt = 0x11;
    return cartridge_.size() > kTitleAt + title.size() &&
           std::equal(title.begin(), title.end(), cartridge_.begin() + kTitleAt,
                      [](char letter, std::uint8_t byte) { return static_cast<std::uint8_t>(letter) == byte; });
  }
  [[nodiscard]] bool is_cartridge_ram(std::uint16_t address) const {
    return has_cartridge_ram_ && address >= kCartridgeRamBase && address < kCartridgeRamBase + kCartridgeRamSize;
  }
  // PB6 is the 64K cartridges' bank. It is an input, and so high, until a program makes it an output.
  [[nodiscard]] std::uint8_t cartridge_byte(std::uint16_t address) const {
    const std::size_t bank = cartridge_.size() > kBankSize && (pins(via_.b, 0xFF) & 0x40) != 0 ? kBankSize : 0;
    const std::size_t at = bank + address;
    return at < cartridge_.size() ? cartridge_[at] : kFloating;
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    cartridge_ram_.fill(0);
    // Mine Storm's random numbers stay the same for ever if they begin with noughts, which a real one's RAM never has
    constexpr std::size_t kSeed = 0x7E;
    ram_[kSeed] = 0x5A;
    ram_[kSeed + 1] = 0x96;
    cpu_.power_on();
    imager_.reset();
    reset_parts();
  }
  // The button on the front. The best score stays: the ROM sees by a mark in the RAM that the power has been on.
  void reset_line() override {
    cpu_.reset();
    reset_parts();
  }
  void reset_parts() {
    via_.reset();
    sound_.update(synth_, frame_cycle_);
    sound_.reset();
    beam_.reset();
    held_ = {};
    sample_ = 0;
    steady_ = false;
  }

  // ---- a cycle ----
  [[nodiscard]] static std::uint8_t pins(const devices::Via6522::Port& port, std::uint8_t inputs) {
    return static_cast<std::uint8_t>((port.or_ & port.ddr) | (inputs & ~port.ddr));
  }
  [[nodiscard]] std::int8_t converter() const { return static_cast<std::int8_t>(via_.a.p); }

  void drive_port_a() {
    constexpr std::uint8_t kSoundLines = 0x18;
    constexpr std::uint8_t kReadSound = 0x08;
    const bool reads = (via_.b.p & kSoundLines) == kReadSound;
    via_.a.p = pins(via_.a, reads ? static_cast<std::uint8_t>(sound_.read()) : 0xFF);
  }
  void drive_ports() {
    constexpr std::uint8_t kAbove = 0x20; // the comparator: the pot is above the converter
    const std::uint8_t lines = pins(via_.b, 0xFF);
    const int pot = controls_.pot((lines >> 1) & 3u);
    via_.b.p = lines;
    drive_port_a();
    if (pot <= converter()) {
      via_.b.p = pins(via_.b, static_cast<std::uint8_t>(~kAbove));
    }
    via_.a.c1 = (port_a_lines() & 0x80) != 0 ? 1 : 0;
  }
  // The buttons' lines, the last of which is the 6522's CA1 too: a light pen or the 3D Imager's hole pulls it.
  [[nodiscard]] std::uint8_t port_a_lines() const {
    const bool pulled = second_ == Second::LightPen ? controls_.pen_sees(beam_)
                        : second_ == Second::Imager ? imager_.at_hole()
                                                    : false;
    return static_cast<std::uint8_t>(controls_.lines() & (pulled ? 0x7F : 0xFF));
  }

  template <class Access>
  void cycle(Access access) {
    drive_ports();
    static_cast<void>(via_.phi2_leading());
    access();
    drive_ports();
    cpu_.irq = via_.phi2_trailing();
    steer();
    advance_clock(1);
  }

  void steer() {
    if ((via_.b.p & 1) == 0) {
      switch ((via_.b.p >> 1) & 3) {
      case 0:
        held_.y = converter();
        break;
      case 1:
        held_.offset = converter();
        break;
      case 2:
        held_.strength = converter();
        break;
      default:
        sample_ = converter();
        break;
      }
    }
    held_.x = converter();
    held_.ramp = !via_.pb7();
    held_.zero = via_.a.c2 == 0;
    if (second_ == Second::Imager) {
      constexpr std::uint8_t kMotor = 0x40;
      constexpr std::uint8_t kPortAOut = 0x40;
      const auto& registers = sound_.registers();
      const bool out = (registers[7] & kPortAOut) != 0;
      imager_.tick(out && (registers[14] & kMotor) == 0);
    }
    beam_.tick(held_, via_.b.c2 != 0, second_ == Second::Imager ? imager_.angle() : std::uint8_t{0});
    const int heard = sample_ * sample_size_;
    if (heard != sample_heard_) {
      synth_.add_delta(static_cast<std::uint32_t>(frame_cycle_), heard - sample_heard_, heard - sample_heard_);
      sample_heard_ = heard;
    }
  }

  // Port B's two lines to the sound chip.
  void drive_sound() {
    constexpr std::uint8_t kWrite = 0x10;
    constexpr std::uint8_t kSelect = 0x08;
    const std::uint8_t lines = pins(via_.b, 0xFF);
    if ((lines & kWrite) == 0) {
      return;
    }
    const std::uint8_t value = pins(via_.a, 0xFF);
    if ((lines & kSelect) != 0) {
      if (value < 16) { // the upper half of the address chooses the chip
        sound_.select_register(value);
      }
    } else {
      sound_.update(synth_, frame_cycle_);
      sound_.write(value);
    }
  }

  // ---- the bus ----
  [[nodiscard]] static bool is_ram(std::uint16_t address) { return address >= 0xC800 && address < 0xD000; }
  [[nodiscard]] static bool is_via(std::uint16_t address) { return address >= 0xD000 && address < 0xD800; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (is_cartridge_ram(address)) {
      return cartridge_ram_[address % kCartridgeRamSize];
    }
    if (address < kBankSize) {
      return cartridge_byte(address);
    }
    if (address >= 0xE000) {
      return rom_[address % kRomSize];
    }
    return is_ram(address) ? ram_[address % kRamSize] : is_via(address) ? via_.peek(address & 15) : kFloating;
  }

  std::uint8_t read(std::uint16_t address) {
    std::uint8_t value = 0;
    if (is_ram(address)) {
      debug_.ram_access(address, false);
    }
    cycle([&] { value = is_via(address) ? via_.read(address & 15) : peek(address); });
    return value;
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (is_ram(address)) {
      debug_.ram_access(address, true);
    }
    cycle([&] {
      if (is_ram(address)) {
        ram_[address % kRamSize] = value;
      } else if (is_cartridge_ram(address)) {
        cartridge_ram_[address % kCartridgeRamSize] = value;
      } else if (is_via(address)) {
        write_via(address & 15, value);
      }
    });
  }
  void write_via(int reg, std::uint8_t value) {
    constexpr int kPortB = 0;
    constexpr int kSecondTimer = 9;
    debug_.port_write(static_cast<std::uint16_t>(0xD000 + reg), value);
    via_.write(reg, value);
    if (reg == kPortB) {
      drive_sound();
    } else if (reg == kSecondTimer && frame_cycle_ >= kShortestRefresh) {
      refreshed_ = true;
    }
  }

  // ---- the picture ----
  [[nodiscard]] bool side_by_side() const { return second_ == Second::Imager && view_ == ImagerView::Both; }
  [[nodiscard]] int picture_width() const { return screen_.width() * (side_by_side() ? 2 : 1); }

  void show() {
    constexpr std::array<int, 3> kWhite = {256, 256, 256};
    if (second_ == Second::Imager && view_ != ImagerView::Bare) {
      show_goggles();
      return;
    }
    screen_.clear();
    screen_.draw(beam_.finished().strokes, kWhite, 100);
    if (afterglow_ > 0) {
      screen_.draw(beam_.before().strokes, kWhite, afterglow_);
    }
    screen_.develop(picture_.data(), picture_width(), sheet());
  }

  // Each eye sees one refresh in two or so: what the last two had for it.
  void show_goggles() {
    if (view_ == ImagerView::Anaglyph) {
      screen_.clear();
      draw_eye(false, true);
      draw_eye(true, true);
      screen_.develop(picture_.data(), picture_width());
      return;
    }
    for (const bool right : {false, true}) {
      if ((right && view_ == ImagerView::Left) || (!right && view_ == ImagerView::Right)) {
        continue;
      }
      screen_.clear();
      draw_eye(right, false);
      screen_.develop(picture_.data() + (side_by_side() && right ? screen_.width() : 0), picture_width());
    }
  }
  void draw_eye(bool right, bool anaglyph) {
    constexpr std::array<int, 3> kRed = {256, 0, 0};
    constexpr std::array<int, 3> kCyan = {0, 256, 256};
    for (const Beam::Pass* pass : {&beam_.finished(), &beam_.before()}) {
      const std::span<const devices::BeamStroke> strokes(pass->strokes);
      for (std::size_t index = 0; index < strokes.size(); ++index) {
        const std::uint8_t angle = pass->angles[index];
        if (Imager::is_right(angle) == right) {
          screen_.draw(strokes.subspan(index, 1),
                       !anaglyph ? Imager::colour(angle, wheel_)
                       : right   ? kCyan
                                 : kRed,
                       100);
        }
      }
    }
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> cartridge_; // empty without one
  std::array<std::uint8_t, kCartridgeRamSize> cartridge_ram_{};
  bool has_cartridge_ram_ = false; // AnimAction's
  Imager::Wheel wheel_ = kOtherGames;
  Second second_;
  Controls controls_;
  std::array<std::uint8_t, kRamSize> ram_{};
  Link link_;
  Cpu cpu_;
  devices::Via6522 via_;
  devices::Ay3891x sound_;
  Beam beam_;
  Imager imager_;
  Beam::Drive held_; // what the converter's switch left on each of its outputs
  std::int8_t sample_ = 0;
  int sample_heard_ = 0;
  bool steady_ = false;    // the last frame ended with the program's own refresh
  bool refreshed_ = false; // and this one has
  SlotBay bay_;
  FirmwareProvider files_; // for the sheets
  MessageSink message_;
  ImageSlot cartridge_slot_;

  // The sheet before the screen
  std::string overlay_name_;
  std::unique_ptr<devices::ScreenArtwork> overlay_;
  std::optional<devices::ColourSheet> sheet_; // as large as the picture
  bool overlay_shown_ = true;
  int overlay_seen_ = 0;
  int overlay_tint_ = 0;

  // Settings
  devices::VectorScreen screen_{Beam::kHalfWidth, Beam::kHalfHeight};
  std::vector<std::uint32_t> picture_;
  int afterglow_ = 0;
  int sample_size_ = 0;
  ImagerView view_ = ImagerView::Both;

  M6809Debug<Cpu> debug_;
  BusDomain bus_domain_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
void Link::instruction_start(std::uint16_t pc) { machine_->debug_.instruction(pc, false); }

class VectrexFactory final : public CoreFactory {
public:
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"vectrex",
                                "",
                                "Vectrex",
                                "Vectrex",
                                "Vitrine contributors",
                                "The console of 1982 with its own upright screen, on which a beam draws lines. Mine "
                                "Storm is built in.",
                                "GCE",
                                1982};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "Motorola 68A09, 1.5 MHz", "vector tube, MC1408 converter",
                                             "AY-3-8912, 8-bit samples", "1K", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "GCE's was sold in America, Milton Bradley's in Europe, with a later ROM.",
                      "gce", {{"gce", "GCE Vectrex"}, {"mb", "MB Vectrex"}});
      schema.add_enum("second_socket", "Second socket",
                      "A second control panel; the light pen, which follows the mouse, for Art Master, AnimAction and "
                      "Melody Master; or the 3D Imager, goggles for 3D Mine Storm, Narrow Escape and Crazy Coaster.",
                      "panel", {{"panel", "Control panel"}, {"light_pen", "Light pen"}, {"imager", "3D Imager"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("picture", "Picture's height", "How finely the lines are drawn.", "960",
                      {{"480", "480"}, {"960", "960"}, {"1440", "1440"}});
      schema.add_int("brightness", "Brightness", "The knob at the back.", 100, 20, 300);
      schema.add_int("glow", "Glow",
                     "The halo round bright lines and dots, in per cent of what we take for a real machine's.", 100, 0,
                     400);
      schema.add_int("afterglow", "Afterglow",
                     "How much of the refresh before is still seen, in per cent. It steadies pictures that flicker.",
                     20, 0, 90);
      schema.add_bool("overlay", "Colour overlay",
                      "The coloured sheet that came with the game, if its picture is in the screen artwork folder.", true);
      schema.add_int(
          "overlay_seen", "Overlay's printing",
          "How bright the overlay's border, title and other solid printing are, in per cent: 100 is a well lit "
          "room, 0 a dark one.",
          85, 0, 100);
      schema.add_int(
          "overlay_tint", "Overlay's tint",
          "How much of the colour of the overlay's clear parts is seen where the screen is dark, in per cent.", 25, 0,
          100);
      schema.add_enum("imager_view", "3D Imager shows",
                      "What the goggles show: both eyes' pictures side by side, one of them, both in one picture for "
                      "red and cyan glasses, or the screen as it is without the goggles.",
                      "both",
                      {{"both", "Both eyes, side by side"},
                       {"left", "Left eye"},
                       {"right", "Right eye"},
                       {"anaglyph", "Red and cyan"},
                       {"bare", "Without goggles"}});
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    using Status = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kRomUs,
         "Vectrex ROM",
         true,
         {{"65d07426b520ddd3115d40f255511e0fd2e20ae7", kRomSize, "Vectrex ROM", Status::Ideal}}},
        {kRomIntl,
         "Vectrex ROM, Europe",
         false,
         {{"77a220d5d98846b606dff608f7b5d00183ec3bab", kRomSize, "Vectrex ROM (284001-1)", Status::Ideal}}}};
    return kFirmware;
  }

  std::span<const ArtworkItem> artwork() const override {
    static const std::vector<ArtworkItem> kItems = [] {
      std::vector<ArtworkItem> items;
      for (const Overlay& overlay : kOverlays) {
        items.push_back({.id = std::string(overlay.id),
                         .title = std::string(overlay.title),
                         .model = {},
                         .names = {},
                         .set = "vectrex",
                         .adds = "The coloured sheet before the screen"});
      }
      return items;
    }();
    return kItems;
  }

  std::map<std::string, std::string> default_bindings() const override { return Controls::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& vectrex_factory() {
  static const VectrexFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
