// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Nintendo's Family Computer of 1983 and the Nintendo Entertainment System: a 2A03, which is a 6502 with the sound and
// a DMA unit, and a 2C02 with a memory of its own for the picture. Both memories go to the cartridge. See docs/nes.md.
//
//   0000h  2K of RAM, four times       2000h  the 2C02's eight registers, again and again
//   4000h  the 2A03's own registers    4020h  the cartridge

#include "cores/nes/nes.h"

#include "common/sha1.h"
#include "cores/nes/cartridge.h"
#include "cores/nes/colours.h"
#include "cores/nes/controllers.h"
#include "cores/nes/disk_slot.h"
#include "cores/nes/image.h"
#include "cores/nes/wanted_controllers.h"
#include "cores/shared/barcode_keys.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/sound/rp2a03/rp2a03.h"
#include "devices/video/ppu2c02/ppu2c02.h"

#include <algorithm>
#include <array>
#include <charconv>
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
using nes::Controllers;
using nes::Plugged;

// The chips' times in clocks of the console's crystal.
struct Timing {
  int clock_hz; // the processor's, rounded
  int cycle;    // of the processor's
  int read;     // from a cycle's start to its access: later for a write
  int write;
  int dot;
  Rational refresh;
};
constexpr Timing kNtsc = {1'789'773, 12, 5, 7, 4, {39'375'000, 655'171}};
constexpr Timing kPal = {1'662'607, 16, 7, 9, 5, {322'445, 6'448}};
constexpr Timing kDendy = {1'773'448, 15, 7, 8, 5, {322'445, 6'448}};

struct Model {
  const char* value;
  const char* name;
  const Timing& timing;
  const devices::PpuKind& ppu;
  nes::Region region;
  bool famicom; // its controllers, its expansion port, and a reset button that leaves the 2C02 alone
  bool rgb;
  int frame;                      // the most cycles in one
  const char* disk_rom = nullptr; // it has the Disk System, with this firmware
};
constexpr const char* kDiskRom = "nes.disksystem";
constexpr const char* kTwinRom = "nes.twinfamicom";
constexpr std::array<Model, 7> kModels = {{
    {"famicom", "Family Computer (Japan)", kNtsc, devices::kPpuNtsc, nes::Region::Ntsc, true, false, 29'800},
    {"famicom_disk", "Family Computer with Disk System (Japan)", kNtsc, devices::kPpuNtsc, nes::Region::Ntsc, true,
     false, 29'800, kDiskRom},
    {"twin", "Sharp Twin Famicom (Japan)", kNtsc, devices::kPpuNtsc, nes::Region::Ntsc, true, false, 29'800, kTwinRom},
    {"nes", "Nintendo Entertainment System (America)", kNtsc, devices::kPpuNtsc, nes::Region::Ntsc, false, false,
     29'800},
    {"nes_pal", "Nintendo Entertainment System (Europe)", kPal, devices::kPpuPal, nes::Region::Pal, false, false,
     33'260},
    {"titler", "Sharp Famicom Titler (Japan)", kNtsc, devices::kPpuNtsc, nes::Region::Ntsc, true, true, 29'800},
    {"dendy", "Dendy (Russia)", kDendy, devices::kPpuDendy, nes::Region::Dendy, true, false, 35'480},
}};

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

struct PluggedName {
  Plugged plugged;
  const char* value;
  const char* label;
};
constexpr std::array<PluggedName, 13> kPlugged = {
    {{Plugged::Pads, "pads", "Two controllers"},
     {Plugged::Four, "four", "Four controllers, by an adapter"},
     {Plugged::Zapper, "zapper", "Controller and Zapper (light gun)"},
     {Plugged::Paddle, "paddle", "Controller and Arkanoid paddle"},
     {Plugged::PowerPad, "powerpad", "Controller and Power Pad or Family Trainer (mat)"},
     {Plugged::BarcodeBattler, "barcode", "Barcode Battler II (Barcode World)"},
     {Plugged::HyperShot, "hypershot", "Konami's Hyper Shot (Hyper Olympic, Hyper Sports)"},
     {Plugged::BandaiGun, "bandaigun", "Bandai's Hyper Shot (Space Shadow's gun)"},
     {Plugged::PartyTap, "partytap", "Party Tap (six buttons for quizzes)"},
     {Plugged::Mahjong, "mahjong", "Capcom's Mahjong controller"},
     {Plugged::Pachinko, "pachinko", "Pachinko controller (with a dial)"},
     {Plugged::PunchingBag, "bag", "Exciting Boxing's punching bag"},
     {Plugged::Tablet, "tablet", "Oeka Kids tablet"}}};

// What an NES 2.0 file says that a game wants, or what it is known to.
Plugged wanted(const nes::Game& game) {
  constexpr std::uint8_t kPads = 1; // or nothing said: most files are like that
  if (game.expansion <= kPads) {
    const std::string sum = sha1_hex(std::as_bytes(std::span(game.prg)));
    std::uint64_t program = 0;
    std::from_chars(sum.data(), sum.data() + 16, program, 16);
    return nes::wanted_controllers(program).value_or(Plugged::Pads);
  }
  switch (game.expansion) {
  case 0x02:
  case 0x03:
    return Plugged::Four;
  case 0x08:
    return Plugged::Zapper;
  case 0x0A:
    return Plugged::BandaiGun;
  case 0x0B:
  case 0x0C:
  case 0x0D:
  case 0x0E:
    return Plugged::PowerPad;
  case 0x0F:
  case 0x10:
    return Plugged::Paddle;
  case 0x12:
    return Plugged::HyperShot;
  case 0x13:
    return Plugged::Pachinko;
  case 0x14:
    return Plugged::PunchingBag;
  case 0x15:
    return Plugged::Mahjong;
  case 0x16:
    return Plugged::PartyTap;
  case 0x17:
    return Plugged::Tablet;
  case 0x18:
    return Plugged::BarcodeBattler;
  default:
    return Plugged::Pads;
  }
}

class Console final : public MachineBase {
public:
  using Cpu = devices::M6502<Console>;
  using Ppu = devices::Ppu2c02<Console>;

  Console(const CoreCreateParams& params, const Model& model)
      : MachineBase(model.name, model.timing.clock_hz, model.frame), model_(model), time_(model.timing),
        message_(params.message), controllers_(controller_, model.famicom), barcodes_(controller_, params.message),
        cpu_(*this, devices::M6502Variant::Ricoh2A03), ppu_(*this, model.ppu), sound_(model.region == nes::Region::Pal),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"nes"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              const nes::Game game = nes::read_image(image);
              if (!nes::Cartridge::knows(game.mapper)) {
                throw std::runtime_error("this cartridge's board (iNES " + std::to_string(game.mapper) +
                                         ") isn't emulated yet");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              insert(image);
              if (!restored) {
                power_on(); // it is changed with the power off
              }
            }),
        disk_slot_({"disk", "Disk", {"fds"}, true},
                   [this](std::shared_ptr<nes::DiskCard> disk) { cartridge_.disk_system().insert(std::move(disk)); }),
        debug_(
            cpu_, [this](std::uint16_t address) { return peek(address); }, devices::M6502Variant::Ricoh2A03),
        bus_domain_([this](std::uint16_t address) { return peek(address); },
                    [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const std::string plugged = params.sync_settings.get_string("controllers");
    if (const auto found = std::ranges::find(kPlugged, plugged, &PluggedName::value); found != kPlugged.end()) {
      chosen_ = found->plugged;
    }
    add_power_buttons();
    picture_.assign(Ppu::kPixels, 0xFF000000U);
    bay_.attach(cartridge_slot_);
    if (model_.disk_rom != nullptr) {
      bay_.attach(disk_slot_);
      turn_button_ = controller_.add_button("Disk Side", "Disk");
      find_disk_rom(params);
      offer<DriveLight>(light_);
    }
    add_domain(ram_domain_);
    add_domain(bus_domain_);
    add_domain(names_domain_);
    add_domain(oam_domain_);
    add_domain(palette_domain_);
    add_domain(cartridge_ram_domain_);
    add_domain(prg_domain_);
    add_domain(chr_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    insert({});
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] Rational refresh_rate() const override { return time_.refresh; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    controllers_.sample(input);
    turn_disk(input);
    draw_card(input);
    cartridge_.restore_kept(); // if what the battery kept has just been loaded
    drawn_ = false;
    while (!drawn_) {
      step();
    }
    if (flags.render_video) {
      paint();
    }
    cartridge_.store_kept();
    cartridge_.end_sound_frame(frame_cycle_, synth_);
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override {
    const int skipped = edges_ ? 0 : kEdge;
    const int height = Ppu::kHeight - 2 * skipped;
    // A dot is 8/7 as wide as high in America, 1.386 times in Europe
    const int width = model_.region == nes::Region::Ntsc ? Ppu::kWidth * 16 / 7 : Ppu::kWidth * 2 * 1386 / 1000;
    return {picture_.data() + static_cast<std::ptrdiff_t>(skipped) * Ppu::kWidth,
            Ppu::kWidth,
            height,
            Ppu::kWidth,
            width,
            2 * height};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    extra_volume_ = static_cast<int>(settings.get_int("cartridge_volume"));
    cartridge_.set_sound_volume(volume_ * extra_volume_ / 100);
    edges_ = settings.get_bool("edges");
    const std::string colours = settings.get_string("colours");
    rgb_ = colours == "rgb" || (colours == "own" && model_.rgb);
    paint();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cartridge_slot_.sync_state(archive);
    if (model_.disk_rom != nullptr) {
      disk_slot_.sync_state(archive);
    }
    batteries_.sync_state(archive);
    archive.section("nes", 1, [&] {
      cpu_.sync_state(archive);
      ppu_.sync_state(archive);
      sound_.sync_state(archive);
      cartridge_.sync_state(archive);
      controllers_.sync_state(archive);
      barcodes_.sync_state(archive);
      battler_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync("bus", bus_);
      archive.sync("master", master_);
      archive.sync("dots_at", dots_at_);
      archive.sync("dots", dots_);
      archive.sync("sprite_page", sprite_page_);
      archive.sync("sprite_byte", sprite_byte_);
      archive.sync("sprites_left", sprites_left_);
      archive.sync_array("pad_read", std::span(pad_read_));
      archive.sync("level", level_);
      archive.sync("turn_held", turn_held_);
    });
    if (archive.is_reading()) {
      paint();
    }
  }

  // ---- the processor's bus ----
  std::uint8_t read(std::uint16_t address) {
    if (address < 0x2000) {
      bus_ = ram_[address % ram_.size()];
    } else if (address < 0x4000) {
      bus_ = ppu_.read(address & 7U);
    } else if (address >= 0x4020) {
      bus_ = cartridge_.read(address, bus_);
    } else if (address == 0x4015) { // it is inside the chip: the bus outside keeps what it had
      return static_cast<std::uint8_t>(sound_.read_status() | (bus_ & 0x20));
    } else if (address == 0x4016 || address == 0x4017) {
      bus_ = read_controller(address & 1U);
    }
    return bus_;
  }
  void write(std::uint16_t address, std::uint8_t value) {
    bus_ = value;
    if (address < 0x2000) {
      debug_.ram_access(address, true);
      ram_[address % ram_.size()] = value;
    } else if (address < 0x4000) {
      debug_.port_write(address, value);
      ppu_.write(address & 7U, value);
    } else if (address >= 0x4020) {
      cartridge_.run_sound(frame_cycle_, synth_);
      cartridge_.write(address, value);
    } else {
      debug_.port_write(address, value);
      if (address == 0x4014) {
        sprite_page_ = value;
        sprites_left_ = kSpriteCycles;
      } else if (address == 0x4016) {
        controllers_.strobe(value);
      } else {
        sound_.write(address & 0x1FU, value);
      }
    }
  }

  // ---- the picture chip's ----
  std::uint8_t ppu_read(std::uint16_t address) { return cartridge_.ppu_read(address, picture_state()); }
  void ppu_write(std::uint16_t address, std::uint8_t value) { cartridge_.ppu_write(address, value); }
  void ppu_address(std::uint16_t address) { cartridge_.ppu_address(address, picture_state()); }

private:
  static constexpr std::int32_t kSpriteCycles = 512;
  static constexpr int kEdge = 8; // lines at the top and the bottom that a television hides

  [[nodiscard]] nes::PictureState picture_state() const {
    const int line = ppu_.line() == model_.ppu.lines - 1 ? -1 : ppu_.line();
    return {dots_, line, ppu_.dot(), ppu_.drawing(), ppu_.fetching_sprites(), ppu_.tall_sprites()};
  }

  // ---- power and reset ----
  void insert(std::span<const std::uint8_t> image) {
    batteries_.remove();
    cartridge_.eject();
    if (!image.empty()) {
      nes::Game game = nes::read_image(image);
      if (message_ && game.region != nes::Region::Any && game.region != model_.region) {
        message_(game.region == nes::Region::Pal ? "This cartridge is for the European console: another model fits it."
                                                 : "This cartridge is for a console with other timing.");
      }
      cartridge_.insert(std::move(game));
      if (const auto memory = cartridge_.kept(); !memory.empty()) {
        batteries_.insert(sha1_hex(std::as_bytes(image)), memory);
      }
    } else if (model_.disk_rom != nullptr) { // the Disk System's adapter is in the slot
      constexpr std::size_t kK = 0x400;
      nes::Game adapter;
      adapter.mapper = nes::Cartridge::kDiskSystem;
      adapter.prg = disk_rom_;
      adapter.ram = 32 * kK;
      adapter.chr_ram = 8 * kK;
      adapter.detailed = true;
      cartridge_.insert(std::move(adapter));
    }
    controllers_.plug(chosen_.value_or(wanted(cartridge_.game())));
    cartridge_ram_domain_.rebind(cartridge_.ram());
    prg_domain_.rebind(cartridge_.prg());
    chr_domain_.rebind(cartridge_.chr());
  }
  void find_disk_rom(const CoreCreateParams& params) {
    constexpr std::size_t kSize = 0x2000;
    if (auto rom = params.firmware ? params.firmware(model_.disk_rom) : std::nullopt; rom && rom->size() == kSize) {
      disk_rom_ = std::move(*rom);
      return;
    }
    disk_rom_.assign(kSize, 0xFF);
    if (message_) {
      message_("The Disk System's ROM is missing: only cartridges start.");
    }
  }
  void draw_card(const InputFrame& input) {
    const bool battler = controllers_.plugged() == Plugged::BarcodeBattler;
    if (!battler && !cartridge_.reads_cards()) {
      return;
    }
    if (const auto card = barcodes_.sample(input)) {
      if (battler) {
        battler_.send(*card, clock_);
      } else {
        cartridge_.swipe(*card);
      }
    }
  }
  void turn_disk(const InputFrame& input) {
    if (model_.disk_rom == nullptr) {
      return;
    }
    const bool held = input.pressed(turn_button_);
    nes::DiskSystem& disks = cartridge_.disk_system();
    if (held && !turn_held_ && disks.has_disk()) {
      disks.turn();
      if (message_) {
        message_("Disk: side " + std::to_string(disks.side() + 1));
      }
    }
    turn_held_ = held;
  }
  void power_on() override {
    ram_.fill(0);
    bus_ = 0;
    master_ = 0;
    dots_at_ = 0;
    dots_ = 0;
    sprites_left_ = 0;
    pad_read_.fill(-2);
    ppu_.power_on();
    sound_.power_on();
    controllers_.power_on();
    cartridge_.power_on(time_.clock_hz);
    cartridge_.set_sound_volume(volume_ * extra_volume_ / 100);
    cpu_.power_on();
    cpu_.set_nmi(false);
    cpu_.set_irq(false);
  }
  void reset_line() override {
    sprites_left_ = 0;
    sound_.reset();
    if (!model_.famicom) {
      ppu_.reset();
    }
    cartridge_.reset();
    cpu_.reset_now();
  }

  // ---- time ----
  void run_dots(std::int64_t until) {
    while (dots_at_ + time_.dot <= until) {
      dots_at_ += time_.dot;
      ++dots_;
      drawn_ = ppu_.tick() || drawn_;
    }
  }
  void begin_cycle(bool writes) { run_dots(master_ + (writes ? time_.write : time_.read)); }
  void end_cycle() {
    master_ += time_.cycle;
    run_dots(master_ - 1);
    sound_.tick();
    cartridge_.tick();
    make_sound();
    cpu_.set_nmi(ppu_.nmi());
    cpu_.set_irq(sound_.interrupt() || cartridge_.interrupt());
    advance_clock(1);
  }
  void step() {
    debug_.decode();
    if ((sprites_left_ != 0 || sound_.wants_sample()) && !cpu_.writing()) {
      run_dma();
    }
    begin_cycle(cpu_.writing());
    cpu_.access();
    end_cycle();
  }

  // The processor is halted at a cycle in which it reads, and reads the same again and again meanwhile. Bytes are read
  // in the first cycle of a pair, and a sprite's are written in the second.
  void run_dma() {
    const std::uint16_t held = cpu_.address();
    int sprite_wait = 1; // the cycle that halts it
    int sample_wait = -1;
    bool have_byte = false;
    while (true) {
      const bool sample = sound_.wants_sample();
      if (!sample && sprites_left_ == 0) {
        break;
      }
      if (sample && sample_wait < 0) {
        sample_wait = 2; // that one, and one for nothing
      }
      const bool first = !sound_.second_half();
      if (sample && sample_wait == 0 && first) {
        begin_cycle(false);
        sound_.take_sample(read(sound_.sample_address()));
        sample_wait = -1;
      } else if (sprites_left_ != 0 && sprite_wait == 0 && first != have_byte) {
        begin_cycle(have_byte);
        if (have_byte) {
          ppu_.write(4, sprite_byte_);
          bus_ = sprite_byte_;
        } else {
          const int at = (kSpriteCycles - sprites_left_) / 2;
          sprite_byte_ = read(static_cast<std::uint16_t>(sprite_page_ << 8 | at));
        }
        have_byte = !have_byte;
        --sprites_left_;
      } else {
        begin_cycle(false);
        static_cast<void>(read(held));
      }
      sprite_wait = std::max(sprite_wait - 1, 0);
      if (sample_wait > 0) {
        --sample_wait;
      }
      end_cycle();
    }
  }

  // ---- the controllers ----
  std::uint8_t read_controller(std::size_t port) {
    polled_ = true;
    // Reading again in the next cycle isn't told from going on reading
    const bool clocks = pad_read_[port] != clock_ - 1;
    pad_read_[port] = clock_;
    constexpr unsigned kDriven = 0x1F;
    unsigned value = controllers_.read(port, clocks, sees_light());
    if (port == 1 && controllers_.plugged() == Plugged::BarcodeBattler) {
      value |= battler_.active(clock_, time_.clock_hz / devices::BarcodeBattlerLine::kBaud) ? 4U : 0U;
    }
    return static_cast<std::uint8_t>((bus_ & ~kDriven) | value);
  }
  // A Zapper answers to a bright dot for about twenty lines after the beam has been there.
  [[nodiscard]] bool sees_light() const {
    constexpr int kLines = 22;
    constexpr int kReach = 2;
    constexpr unsigned kBright = 380; // of three times 255
    const int below = ppu_.line() - controllers_.aim_y();
    if (!controllers_.has_gun() || below < 0 || below > kLines ||
        (below == 0 && ppu_.dot() <= controllers_.aim_x() + kReach)) {
      return false;
    }
    for (int x = std::max(controllers_.aim_x() - kReach, 0); x <= std::min(controllers_.aim_x() + kReach, 255); ++x) {
      const std::uint32_t colour = nes::kComposite[ppu_.drawn(x, controllers_.aim_y()) & 0x1FFU];
      if ((colour >> 16 & 0xFFU) + (colour >> 8 & 0xFFU) + (colour & 0xFFU) > kBright) {
        return true;
      }
    }
    return false;
  }

  // ---- sound and picture ----
  void make_sound() {
    int level = sound_.level();
    if (cartridge_.has_sound()) {
      level += cartridge_.tick_sound() * extra_volume_ / 100;
    }
    constexpr int kDivisor = 260; // a television is quieter than the chip could be
    level = level * volume_ / kDivisor;
    if (level != level_) {
      synth_.add_delta(sound_time(), level - level_, level - level_);
      level_ = level;
    }
  }
  void paint() {
    const auto& colours = rgb_ ? nes::kRgb : nes::kComposite;
    std::ranges::transform(ppu_.picture(), picture_.begin(), [&](std::uint16_t dot) { return colours[dot & 0x1FFU]; });
  }

  // ---- for the debugger ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < 0x2000) {
      return ram_[address % ram_.size()];
    }
    if (address < 0x4000) {
      return ppu_.peek(address & 7U);
    }
    if (address >= 0x4020) {
      return cartridge_.peek(address, bus_);
    }
    return address == 0x4015 ? sound_.peek_status() : bus_;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < 0x2000) {
      ram_[address % ram_.size()] = value;
    } else if (address >= 0x6000 && address < 0x8000) {
      cartridge_.write(address, value);
    }
  }

  struct Light final : DriveLight {
    explicit Light(const nes::Cartridge& cartridge) : cartridge_(cartridge) {}
    [[nodiscard]] bool light_on() const override { return cartridge_.disk_system().busy(); }
    [[nodiscard]] std::string light_label() const override { return "Disk"; }

  private:
    const nes::Cartridge& cartridge_;
  };

  const Model& model_;
  const Timing& time_;
  MessageSink message_;
  std::optional<Plugged> chosen_;
  Controllers controllers_;
  BarcodeKeys barcodes_;
  devices::BarcodeBattlerLine battler_;
  nes::Cartridge cartridge_;
  Cpu cpu_;
  Ppu ppu_;
  devices::Rp2a03Sound sound_;
  CartridgeBatteries batteries_{"NES cartridges"};

  std::array<std::uint8_t, 0x800> ram_{};
  std::uint8_t bus_ = 0;
  std::int64_t master_ = 0;  // the crystal's clocks at the start of the cycle
  std::int64_t dots_at_ = 0; // and those that the picture has done
  std::int64_t dots_ = 0;
  std::uint8_t sprite_page_ = 0;
  std::uint8_t sprite_byte_ = 0;
  std::int32_t sprites_left_ = 0;
  std::array<std::int64_t, 2> pad_read_{}; // when each port was read last
  std::int32_t level_ = 0;
  bool drawn_ = false;
  std::size_t turn_button_ = 0;
  bool turn_held_ = false;
  std::vector<std::uint8_t> disk_rom_;

  int volume_ = 75;
  int extra_volume_ = 100;
  bool edges_ = true;
  bool rgb_ = false;
  std::vector<std::uint32_t> picture_;

  SlotBay bay_;
  ImageSlot cartridge_slot_;
  nes::DiskSlot disk_slot_;
  Light light_{cartridge_};
  M6502Debug<Cpu> debug_;
  BusDomain bus_domain_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain names_domain_{"Names", cartridge_.names()};
  ByteSpanDomain oam_domain_{"OAM", ppu_.oam()};
  ByteSpanDomain palette_domain_{"Palette", ppu_.palette()};
  ByteSpanDomain cartridge_ram_domain_{"Cartridge RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain prg_domain_{"PRG", std::span<std::uint8_t>{}, false};
  ByteSpanDomain chr_domain_{"CHR", std::span<std::uint8_t>{}};
};

class NesFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"nes",
                                "",
                                "Famicom / NES",
                                "Nintendo Family Computer and Entertainment System",
                                "Vitrine contributors",
                                "Nintendo's Family Computer of 1983 and the Nintendo Entertainment System, with the "
                                "boards and sound chips of their cartridges, and its Disk System.",
                                "Nintendo",
                                1983};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr const char* kMemory = "2K, and 2K for the picture";
    static constexpr ModelParts kParts[] = {
        {"famicom", "Ricoh 2A03 (6502), 1.79 MHz", "Ricoh 2C02, 256 by 240 dots", "2A03, 5 voices", kMemory,
         "cartridge"},
        {"famicom_disk", "Ricoh 2A03 (6502), 1.79 MHz", "Ricoh 2C02, 256 by 240 dots", "2A03, 5 voices, and RP2C33",
         "2K, 2K for the picture, 40K in the adapter", "Disk Card, cartridge"},
        {"twin", "Ricoh 2A03 (6502), 1.79 MHz", "Ricoh 2C02, 256 by 240 dots", "2A03, 5 voices, and RP2C33",
         "2K, 2K for the picture, 40K in the adapter", "Disk Card, cartridge"},
        {"nes", "Ricoh 2A03 (6502), 1.79 MHz", "Ricoh 2C02, 256 by 240 dots", "2A03, 5 voices", kMemory, "cartridge"},
        {"nes_pal", "Ricoh 2A07 (6502), 1.66 MHz", "Ricoh 2C07, 256 by 240 dots", "2A07, 5 voices", kMemory,
         "cartridge"},
        {"titler", "Ricoh 2A03 (6502), 1.79 MHz", "Ricoh 2C05, 256 by 240 dots, RGB", "2A03, 5 voices", kMemory,
         "cartridge"},
        {"dendy", "UMC UA6527P (6502), 1.77 MHz", "UMC UA6538, 256 by 240 dots", "UA6527P, 5 voices", kMemory,
         "cartridge"}};
    return kParts;
  }

  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema()); }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.value, model.name});
      }
      schema.add_enum("model", "Model",
                      "Japan and America have 60 pictures a second, Europe 50. The Dendy is a copy that has 50 as well "
                      "and runs the Japanese games at nearly their own speed. The Titler has clearer colours, some of "
                      "them others.",
                      kModels.front().value, std::move(models));
      std::vector<SettingOption> plugged = {{"auto", "What the game wants"}};
      for (const PluggedName& name : kPlugged) {
        plugged.push_back({name.value, name.label});
      }
      schema.add_enum(
          "controllers", "Controllers",
          "Vitrine plugs in what it knows a game to want, or what the cartridge's file (NES 2.0) says. Choose "
          "it yourself for a game that it doesn't know.",
          "auto", std::move(plugged));
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      schema.add_int("cartridge_volume", "Volume of the cartridge's own sound",
                     "Some Japanese cartridges have a sound chip. The other consoles don't play it.", 100, 0, 100);
      schema.add_enum("colours", "Colours", "", "own",
                      {{"own", "The model's own"}, {"composite", "Composite video"}, {"rgb", "RGB chip"}});
      schema.add_bool("edges", "Show the whole height",
                      "A television hides the first and last eight lines, where some games have rubbish.", true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    constexpr std::size_t kSize = 0x2000;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kDiskRom,
         "Disk System ROM (for the model with it)",
         false,
         {{"57fe1bdee955bb48d357e463ccbf129496930b62", kSize, "rp2c33a-01a.bin", KnownDump::Status::Ideal},
          {"af5af53f66982e749643fdf8b2acbb7d4d3ed229", kSize, "rp2c33-01.bin, the first ones",
           KnownDump::Status::Acceptable}}},
        {kTwinRom,
         "Twin Famicom's disk ROM (for that model)",
         false,
         {{"e4e41472c454f928e53eb10e0509bf7d1146ecc1", kSize, "rp2c33a-02.bin", KnownDump::Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return Controllers::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params, find_model(params.sync_settings.get_string("model")));
  }
};

} // namespace

const emu::CoreFactory& nes_factory() {
  static const NesFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
