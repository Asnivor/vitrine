// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Nintendo's Virtual Boy of 1995: an NVC (NEC's V810 and what goes round it) at 20 MHz, a picture for each eye in four
// shades of red, six voices, and cartridges.
//
//   00000000h  the picture processor and its memory
//   01000000h  the sound
//   02000000h  the link, the pad, the timer, the waits
//   04000000h  a cartridge's own chips, which none that was sold has
//   05000000h  64K of RAM
//   06000000h  a cartridge's RAM
//   07000000h  its ROM
//   08000000h  all of it again, 32 times: the processor starts at the ROM's end
//
// See docs/vboy.md.

#include "cores/vboy/vboy.h"

#include "common/least.h"
#include "common/sha1.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/v810_debug.h"
#include "cores/vboy/ports.h"
#include "devices/cpu/v810/v810.h"
#include "devices/sound/vboy_vsu/vboy_vsu.h"
#include "devices/video/vboy_vip/vboy_vip.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::V810Access;
using devices::VboyVip;
using devices::VboyVsu;

constexpr int kClockHz = 20'000'000;
constexpr std::size_t kLargestRom = 0x1000000;
constexpr std::size_t kSmallestRom = 0x400; // room for the vectors at its end
constexpr std::uint32_t kAddressBits = 0x07FFFFFF;
constexpr std::uint16_t kFlatBattery = 0x0001; // the pad's low-battery status bit

struct Contact {
  const char* control;
  std::uint16_t bit;
  const char* binding;
};
// With the pad's bits, of which the first two are no buttons: a flat battery, and the pad's signature.
constexpr std::array<Contact, 14> kContacts = {{{"P1 L Up", 0x0800, "Up, Pad1 Up, Pad1 LStickUp"},
                                                {"P1 L Down", 0x0400, "Down, Pad1 Down, Pad1 LStickDown"},
                                                {"P1 L Left", 0x0200, "Left, Pad1 Left, Pad1 LStickLeft"},
                                                {"P1 L Right", 0x0100, "Right, Pad1 Right, Pad1 LStickRight"},
                                                {"P1 R Up", 0x0040, "I, Pad1 RStickUp"},
                                                {"P1 R Down", 0x8000, "K, Pad1 RStickDown"},
                                                {"P1 R Left", 0x4000, "J, Pad1 RStickLeft"},
                                                {"P1 R Right", 0x0080, "L, Pad1 RStickRight"},
                                                {"P1 B", 0x0008, "Z, Pad1 X, Pad1 A"},
                                                {"P1 A", 0x0004, "X, Pad1 B"},
                                                {"P1 L", 0x0020, "A, Pad1 LB, Pad1 LT"},
                                                {"P1 R", 0x0010, "S, Pad1 RB, Pad1 RT"},
                                                {"P1 Select", 0x2000, "Backspace, Pad1 Back"},
                                                {"P1 Start", 0x1000, "Return, Pad1 Start"}}};
constexpr std::uint16_t kSignature = 0x0002;

// How the two pictures come to one screen.
enum class View : std::uint8_t { Left, Right, Parallel, Crossed, RedCyan, RedBlue };
struct ViewName {
  View view;
  const char* name;
  const char* label;
};
constexpr std::array<ViewName, 6> kViews = {{{View::Left, "left", "Left eye"},
                                             {View::Right, "right", "Right eye"},
                                             {View::Parallel, "parallel", "Side by side"},
                                             {View::Crossed, "crossed", "Side by side, for crossed eyes"},
                                             {View::RedCyan, "red_cyan", "Red and cyan glasses"},
                                             {View::RedBlue, "red_blue", "Red and blue glasses"}}};

// The processor's 128M as it sees them.
class AddressSpace final : public MemoryDomain {
public:
  using Peek = std::function<std::uint8_t(std::uint32_t)>;
  using Poke = std::function<void(std::uint32_t, std::uint8_t)>;

  AddressSpace(Peek peek, Poke poke) : peek_(std::move(peek)), poke_(std::move(poke)) {}

  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return std::uint64_t{kAddressBits} + 1; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return peek_(static_cast<std::uint32_t>(address & kAddressBits));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    poke_(static_cast<std::uint32_t>(address & kAddressBits), value);
  }

private:
  Peek peek_;
  Poke poke_;
};

class Console final : public MachineBase {
  using Cpu = devices::V810<Console, devices::V810Kind::Nvc>;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Virtual Boy", kClockHz, VboyVip::kFrameClocks), cpu_(*this),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"vb", "vboy", "bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.size() < kSmallestRom || image.size() > kLargestRom || !std::has_single_bit(image.size())) {
                throw std::runtime_error("a Virtual Boy cartridge has 1K to 16M, and a power of two");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              insert(image, restored);
            }),
        debug_(
            cpu_, clock_, [this](std::uint32_t address) { return peek_half(address); }, "NVC (V810)", true),
        bus_([this](std::uint32_t address) { return peek(address); },
             [this](std::uint32_t address, std::uint8_t value) { poke(address, value); }) {
    battery_low_ = params.sync_settings.get_string("battery") == "low";
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      contacts_[index] = controller_.add_button(kContacts[index].control, "Controls");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(cartridge_ram_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    held_ = static_cast<std::uint16_t>(kSignature | (battery_low_ ? kFlatBattery : 0));
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      if (input.pressed(contacts_[index])) {
        held_ = static_cast<std::uint16_t>(held_ | kContacts[index].bit);
      }
    }
    while (frame_cycle_ < VboyVip::kFrameClocks) {
      if (cpu_.halted()) { // nothing to do until something asks
        advance_clock(
            static_cast<int>(std::clamp<std::int64_t>(due_ - clock_ - 1, 0, VboyVip::kFrameClocks - frame_cycle_ - 1)));
      } else if (cpu_.at_instruction()) {
        debug_.instruction(cpu_.pc(), std::exchange(entered_, false));
      }
      advance_clock(cpu_.step());
      entered_ = entered_ || cpu_.interrupted();
      if (clock_ >= due_) {
        catch_up(clock_);
      }
    }
    catch_up(clock_);
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    const int width = two_pictures() ? 2 * VboyVip::kWidth : VboyVip::kWidth;
    return {pixels_.data(), width, VboyVip::kHeight, width, width, VboyVip::kHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    const std::string view = settings.get_string("view");
    const auto found =
        std::find_if(kViews.begin(), kViews.end(), [&](const ViewName& name) { return name.name == view; });
    view_ = found != kViews.end() ? found->view : View::Left;
    grey_ = settings.get_string("colour") == "grey";
    draw();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("vboy", 1, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      cpu_.sync_state(archive);
      vip_.sync_state(archive);
      vsu_.sync_state(archive);
      timer_.sync_state(archive);
      pad_.sync_state(archive);
      link_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("cartridge_ram", std::span(cartridge_ram_));
      archive.sync("waits", waits_);
      archive.sync("synced", synced_);
      archive.sync("due", due_);
      archive.sync("next_sample", next_sample_);
      archive.sync("left", level_.left);
      archive.sync("right", level_.right);
    });
    if (archive.is_reading()) {
      draw();
    }
  }

  // ---- the processor's side (devices::V810) ----
  std::uint32_t v810_read(std::uint32_t address, int bytes) {
    if (bytes == 4) {
      const std::uint32_t low = read_half(address);
      return low | read_half(address + 2) << 16;
    }
    const std::uint32_t half = read_half(address);
    return bytes == 2 ? half : half >> ((address & 1) * 8) & 0xFF;
  }
  void v810_write(std::uint32_t address, std::uint32_t value, int bytes) {
    if (bytes == 4) {
      write_half(address, value & 0xFFFF, 0xFFFF);
      write_half(address + 2, value >> 16, 0xFFFF);
    } else if (bytes == 2) {
      write_half(address, value & 0xFFFF, 0xFFFF);
    } else {
      write_byte(address, value);
    }
  }
  // Ports are memory here.
  std::uint32_t v810_read_port(std::uint32_t address, int bytes) { return v810_read(address, bytes); }
  void v810_write_port(std::uint32_t address, std::uint32_t value, int bytes) { v810_write(address, value, bytes); }
  std::uint32_t v810_fetch(std::uint32_t address) {
    return region(address) == kRom ? rom_half(address) : read_half(address);
  }
  // What the bus adds, in clocks: two halfwords for a word.
  int v810_wait(std::uint32_t address, int bytes, V810Access access) const {
    int wait = 1;
    switch (region(address)) {
    case kPicture:
      wait = access == V810Access::Write || access == V810Access::WritePort || (address & 0x7FFFF) - 0x40000 < 0x20000
                 ? 2
                 : 5;
      break;
    case kExpansion:
      wait = (waits_ & 2) != 0 ? 1 : 2;
      break;
    case kRom:
      wait = (waits_ & 1) != 0 ? 1 : 2;
      break;
    default:
      break;
    }
    return bytes == 4 ? wait * 2 + 2 : wait;
  }

private:
  enum Region : unsigned {
    kPicture = 0,
    kSound = 1,
    kPorts = 2,
    kExpansion = 4,
    kRam = 5,
    kCartridgeRam = 6,
    kRom = 7
  };
  static constexpr std::size_t kRamSize = 0x10000;

  [[nodiscard]] static unsigned region(std::uint32_t address) { return address >> 24 & 7; }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    vip_.power_on();
    cpu_.power_on();
    reset_line();
  }
  void reset_line() override {
    catch_up(clock_);
    vip_.reset();
    vsu_.reset();
    timer_.reset();
    pad_.reset();
    link_.reset();
    cpu_.reset();
    waits_ = 0;
    entered_ = false;
    plan();
  }
  void insert(std::span<const std::uint8_t> image, bool restored) {
    batteries_.remove();
    if (!restored) {
      cartridge_ram_.fill(0);
    }
    rom_.assign(image.begin(), image.end());
    if (rom_.empty()) {
      rom_.assign(kEmpty.begin(), kEmpty.end());
    } else {
      batteries_.insert(sha1_hex(std::as_bytes(image)), cartridge_ram_);
    }
    rom_mask_ = static_cast<std::uint32_t>(rom_.size() - 1);
    rom_domain_.rebind(std::span(rom_));
    if (!restored) {
      power_on(); // it goes in with the power off
    }
  }

  // ---- time: the parts beside the processor are brought up to it when it looks at them, or when they have news ----
  [[nodiscard]] std::int64_t now() const { return clock_ + cpu_.elapsed(); }
  void catch_up(std::int64_t time) {
    if (time > synced_) {
      const int clocks = static_cast<int>(time - synced_);
      vip_.advance(clocks);
      timer_.advance(clocks);
      pad_.advance(clocks);
      link_.advance(clocks);
      synced_ = time;
    }
    for (; next_sample_ <= time; next_sample_ += VboyVsu::kSampleClocks) {
      play(vsu_.sample());
    }
    plan();
  }
  void plan() {
    due_ = synced_ +
           least(vip_.clocks_to_event(), timer_.clocks_to_event(), pad_.clocks_to_event(), link_.clocks_to_event());
    constexpr int kLinkLevel = 3, kPictureLevel = 4, kTimerLevel = 1;
    cpu_.set_interrupt(vip_.interrupt()     ? kPictureLevel
                       : link_.interrupt()  ? kLinkLevel
                       : timer_.interrupt() ? kTimerLevel
                                            : Cpu::kNoInterrupt);
  }
  void play(VboyVsu::Level sample) {
    constexpr int kGain = 36;
    const auto scaled = [this](int level) { return level * kGain * volume_ / 100; };
    const VboyVsu::Level level{scaled(sample.left), scaled(sample.right)};
    if (level.left != level_.left || level.right != level_.right) {
      const std::int64_t time = frame_cycle_ + (next_sample_ - clock_);
      synth_.add_delta(static_cast<std::uint32_t>(std::clamp<std::int64_t>(time, 0, VboyVip::kFrameClocks - 1)),
                       level.left - level_.left, level.right - level_.right);
      level_ = level;
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint32_t rom_half(std::uint32_t address) const {
    const std::uint32_t place = address & rom_mask_ & ~1U;
    return rom_[place] | static_cast<std::uint32_t>(rom_[place + 1]) << 8;
  }
  std::uint32_t read_half(std::uint32_t address) {
    const std::size_t place = address & (kRamSize - 2);
    switch (region(address)) {
    case kPicture:
      catch_up(now());
      return vip_.read(address);
    case kPorts:
      catch_up(now());
      return read_port(address);
    case kRam:
      debug_.ram_access(address & kAddressBits, false);
      return ram_[place] | static_cast<std::uint32_t>(ram_[place + 1]) << 8;
    case kCartridgeRam:
      return cartridge_ram_[place] | static_cast<std::uint32_t>(cartridge_ram_[place + 1]) << 8;
    case kRom:
      return rom_half(address);
    default:
      return 0;
    }
  }
  void write_half(std::uint32_t address, std::uint32_t value, std::uint32_t mask) {
    if (region(address) == kPicture) {
      catch_up(now());
      vip_.write(address, static_cast<std::uint16_t>(value), static_cast<std::uint16_t>(mask));
      plan();
      return;
    }
    for (unsigned index = 0; index < 2; ++index) {
      if ((mask >> (index * 8) & 0xFF) != 0) {
        write_byte((address & ~1U) + index, value >> (index * 8));
      }
    }
  }
  void write_byte(std::uint32_t address, std::uint32_t value) {
    const auto byte = static_cast<std::uint8_t>(value);
    const std::size_t place = address & (kRamSize - 1);
    switch (region(address)) {
    case kPicture: // the registers take the whole of what is on the bus
      if ((address & 1) != 0) {
        write_half(address, (value & 0xFF) << 8, 0xFF00);
      } else {
        write_half(address, value & 0xFFFF, 0x00FF);
      }
      break;
    case kSound: // a byte at every fourth address
      if ((address & 3) == 0) {
        catch_up(now());
        vsu_.write(address, byte);
      }
      break;
    case kPorts:
      catch_up(now());
      write_port(address, byte);
      plan();
      break;
    case kRam:
      debug_.ram_access(address & kAddressBits, true);
      ram_[place] = byte;
      break;
    case kCartridgeRam:
      cartridge_ram_[place] = byte;
      break;
    default:
      break;
    }
  }

  // The same for these.
  [[nodiscard]] std::uint8_t read_port(std::uint32_t address) const {
    if ((address & 2) != 0) {
      return 0;
    }
    const unsigned which = address >> 2 & 15;
    switch (which) {
    case 0:
    case 1:
    case 2:
    case 3:
      return link_.read(which);
    case 4:
    case 5:
      return pad_.data(which == 5);
    case 6:
    case 7:
      return timer_.counter(which == 7);
    case 8:
      return timer_.control();
    case 9:
      return static_cast<std::uint8_t>(0xFC | waits_);
    case 10:
      return pad_.control();
    default:
      return 0;
    }
  }
  void write_port(std::uint32_t address, std::uint8_t value) {
    if ((address & 3) != 0) {
      return;
    }
    debug_.port_write(address & 0x3F, value);
    const unsigned which = address >> 2 & 15;
    switch (which) {
    case 0:
    case 1:
    case 2:
      link_.write(which, value);
      break;
    case 6:
    case 7:
      timer_.write_reload(which == 7, value);
      break;
    case 8:
      timer_.write_control(value);
      break;
    case 9:
      waits_ = value & 3;
      break;
    case 10:
      if (pad_.write_control(value, held_)) {
        polled_ = true;
      }
      break;
    default:
      break;
    }
  }

  // ---- the host's look at it, which changes nothing ----
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    const std::size_t place = address & (kRamSize - 1);
    switch (region(address)) {
    case kPicture:
      return static_cast<std::uint8_t>(vip_.read(address) >> ((address & 1) * 8));
    case kPorts:
      return (address & 1) != 0 ? std::uint8_t{0} : read_port(address);
    case kRam:
      return ram_[place];
    case kCartridgeRam:
      return cartridge_ram_[place];
    case kRom:
      return rom_[address & rom_mask_];
    default:
      return 0;
    }
  }
  [[nodiscard]] std::uint32_t peek_half(std::uint32_t address) const {
    return peek(address & ~1U) | static_cast<std::uint32_t>(peek(address | 1)) << 8;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    const std::size_t place = address & (kRamSize - 1);
    switch (region(address)) {
    case kPicture:
      vip_.write(address, static_cast<std::uint16_t>(value << ((address & 1) * 8)),
                 (address & 1) != 0 ? std::uint16_t{0xFF00} : std::uint16_t{0x00FF});
      break;
    case kRam:
      ram_[place] = value;
      break;
    case kCartridgeRam:
      cartridge_ram_[place] = value;
      break;
    default:
      break;
    }
  }

  // ---- the picture ----
  [[nodiscard]] bool two_pictures() const { return view_ == View::Parallel || view_ == View::Crossed; }
  // A light of 0 to kBrightest as a screen's 0 to 255, whose own light goes with about the square of that.
  [[nodiscard]] static std::array<std::uint8_t, VboyVip::kBrightest + 1> make_levels() {
    std::array<std::uint8_t, VboyVip::kBrightest + 1> levels{};
    constexpr int kFull = 255;
    int level = 0;
    for (std::size_t light = 0; light < levels.size(); ++light) {
      while (level < kFull &&
             (level + 1) * (level + 1) * VboyVip::kBrightest <= static_cast<int>(light) * kFull * kFull) {
        ++level;
      }
      levels[light] = static_cast<std::uint8_t>(level);
    }
    return levels;
  }
  void draw() {
    static const auto kLevels = make_levels();
    static constexpr std::uint32_t kOpaque = 0xFF000000;
    static constexpr std::uint32_t kRed = 0x010000, kBlue = 0x000001, kCyan = 0x000101, kGrey = 0x010101;
    const std::uint32_t own = grey_ ? kGrey : kRed;
    const auto left = vip_.picture(0);
    const auto right = vip_.picture(1);
    if (!two_pictures()) {
      std::uint32_t left_colour = view_ == View::Right ? 0 : own;
      std::uint32_t right_colour = view_ == View::Right ? own : 0;
      if (view_ == View::RedCyan || view_ == View::RedBlue) {
        left_colour = kRed;
        right_colour = view_ == View::RedCyan ? kCyan : kBlue;
      }
      for (std::size_t dot = 0; dot < VboyVip::kDots; ++dot) {
        pixels_[dot] = kOpaque | (kLevels[left[dot]] * left_colour + kLevels[right[dot]] * right_colour);
      }
      return;
    }
    const auto first = view_ == View::Parallel ? left : right;
    const auto second = view_ == View::Parallel ? right : left;
    std::uint32_t* out = pixels_.data();
    for (std::size_t line = 0; line < VboyVip::kDots; line += VboyVip::kWidth) {
      for (const auto picture : {first, second}) {
        for (const std::uint8_t light : picture.subspan(line, VboyVip::kWidth)) {
          *out++ = kOpaque | kLevels[light] * own;
        }
      }
    }
  }

  // What the processor finds without a cartridge.
  static constexpr std::array<std::uint8_t, 2> kEmpty = {0xFF, 0xFF};

  std::vector<std::uint8_t> rom_{kEmpty.begin(), kEmpty.end()};
  std::uint32_t rom_mask_ = static_cast<std::uint32_t>(kEmpty.size() - 1);
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kRamSize> cartridge_ram_{};
  Cpu cpu_;
  VboyVip vip_;
  VboyVsu vsu_;
  vboy::Timer timer_;
  vboy::PadPort pad_;
  vboy::LinkPort link_;
  std::uint8_t waits_ = 0;

  std::int64_t synced_ = 0; // what the parts have been brought up to
  std::int64_t due_ = 0;    // when the next of them has news
  std::int64_t next_sample_ = 0;
  VboyVsu::Level level_{};
  bool entered_ = false; // an interrupt, for the debugger

  std::array<std::size_t, kContacts.size()> contacts_{};
  std::uint16_t held_ = kSignature;
  bool battery_low_ = false;
  View view_ = View::Left;
  bool grey_ = false;
  int volume_ = 75;
  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(VboyVip::kDots * 2);

  CartridgeBatteries batteries_{"VirtualBoy-cartridges"};
  ImageSlot cartridge_slot_;
  SlotBay bay_;
  V810Debug<Cpu> debug_;
  AddressSpace bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain cartridge_ram_domain_{"Cartridge RAM", std::span<std::uint8_t>(cartridge_ram_)};
  ByteSpanDomain rom_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
};

class VboyFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"vboy",
                                "",
                                "Virtual Boy",
                                "Nintendo Virtual Boy",
                                "Vitrine contributors",
                                "Nintendo's console of 1995 that one looks into: a picture for each eye, all in red.",
                                "Nintendo",
                                1995};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "NEC NVC (V810), 20 MHz", "VIP, two columns of 224 red LEDs behind swinging mirrors, 384 by 224 dots",
         "VSU, 5 wave voices and noise, stereo", "64K, 256K for the picture", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("battery", "Battery", "The console pad's battery status.", "full",
                      {{"full", "Full"}, {"low", "Low"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      std::vector<SettingOption> views;
      for (const ViewName& view : kViews) {
        views.push_back({view.name, view.label});
      }
      schema.add_enum("view", "Picture",
                      "The console has a picture for each eye. Side by side, look past the screen, or cross your eyes "
                      "for the other one; glasses need a red filter on the left.",
                      "left", std::move(views));
      schema.add_enum("colour", "Colour", "Glasses have their own colours.", "red",
                      {{"red", "Red, as the console's"}, {"grey", "Grey"}});
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    for (const Contact& contact : kContacts) {
      keys[contact.control] = contact.binding;
    }
    return keys;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& vboy_factory() {
  static const VboyFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
