// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) PSI, kasami, partlyhuman and the contributors of LoopyMSE and Gloopy
// Derived from: Gloopy @ a87f853d21 src/core/{loopy_io,cart}.cpp, src/core/sh2/sh2_bus.cpp and src/printer/printer.cpp
// (the board's registers, what each access takes, where the ROM prints)
// Modifications: Copyright (C) 2026 Vitrine contributors

// Casio's Loopy of 1995: an SH7021 at 16 MHz with its ROM inside, the RH-7500 for the picture, the uPD937 of Casio's
// keyboards for the sound, and a printer of stickers. The areas, by the address's bits 24 to 26:
//
//   0  the processor's ROM
//   1  512K of RAM
//   2  the cartridge's RAM, a byte at a time
//   4  the picture's chip, whose address decoder also has the board's registers (5D000h) and the panel of the sound
//      chip (80000h)
//   5  the processor's own registers
//   6  the cartridge's ROM
//   7  with bit 27, the processor's 1K of RAM
//
// See docs/loopy.md.

#include "cores/loopy/loopy.h"

#include "common/sha1.h"
#include "cores/loopy/seal_printer.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/sh_debug.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/sh1/sh7021.h"
#include "devices/sound/upd937/upd937.h"
#include "devices/storage/cartridge/loopy/loopy_cartridge.h"
#include "devices/video/rh7500/rh7500.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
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
using devices::Rh7500;
using devices::Upd937;

constexpr int kClockHz = 16'000'000;
constexpr int kFrameClocks = static_cast<int>(Rh7500::kFrameClocks);
constexpr std::uint32_t kAddressBits = 0x0FFFFFFF;
constexpr std::uint32_t kWideBus = 0x08000000;
constexpr const char* kMainRom = "loopy.bios";
constexpr const char* kSoundRom = "loopy.sound";

struct Contact {
  const char* control;
  std::uint16_t bit;
  const char* binding;
};
// The bits are those of the two words that the pad is read in, the second one from bit 12.
constexpr std::array<Contact, 11> kContacts = {{{"P1 Up", 0x1000, "Up, Pad1 Up, Pad1 LStickUp"},
                                                {"P1 Down", 0x2000, "Down, Pad1 Down, Pad1 LStickDown"},
                                                {"P1 Left", 0x4000, "Left, Pad1 Left, Pad1 LStickLeft"},
                                                {"P1 Right", 0x8000, "Right, Pad1 Right, Pad1 LStickRight"},
                                                {"P1 A", 0x0100, "X, Pad1 A"},
                                                {"P1 B", 0x0800, "S, Pad1 B"},
                                                {"P1 C", 0x0400, "Z, Pad1 X"},
                                                {"P1 D", 0x0200, "A, Pad1 Y"},
                                                {"P1 L", 0x0004, "Q, Pad1 LB, Pad1 LT"},
                                                {"P1 R", 0x0008, "W, Pad1 RB, Pad1 RT"},
                                                {"P1 Start", 0x0002, "Return, Pad1 Start"}}};
constexpr std::uint16_t kPadThere = 1;
constexpr const char* kMouseLeft = "P1 Mouse Left";
constexpr const char* kMouseRight = "P1 Mouse Right";

// The processor's 256M as it sees them.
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

// A cartridge of two chips, as they are when each has been read by itself: by their places on the board
std::optional<std::vector<std::uint8_t>> join_chips(std::span<const NamedFile> files) {
  struct Chip {
    std::string place;
    std::span<const std::uint8_t> data;
  };
  std::vector<Chip> chips;
  for (const NamedFile& file : files) {
    const std::size_t dot = file.name.rfind('.');
    const std::string place = dot == std::string::npos ? std::string() : file.name.substr(dot + 1);
    if (place.starts_with("ic") || place.starts_with("lsi")) {
      chips.push_back({place, file.data});
    }
  }
  if (chips.empty()) {
    return std::nullopt;
  }
  std::ranges::sort(chips, {}, &Chip::place);
  std::vector<std::uint8_t> image;
  for (const Chip& chip : chips) {
    image.insert(image.end(), chip.data.begin(), chip.data.end());
  }
  return image;
}

class Console final : public MachineBase {
  using Cpu = devices::Sh7021<Console>;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Loopy", kClockHz, kFrameClocks), main_rom_(rom(params, kMainRom, Cpu::kRomSize)),
        sound_rom_(rom(params, kSoundRom, Upd937::kRomSize)),
        has_mouse_(params.sync_settings.get_string("controller") == "mouse"),
        has_seals_(params.sync_settings.get_bool("seals")), cpu_(*this, main_rom_), sound_(sound_rom_, kClockHz),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.size() < devices::kSmallestLoopyCartridge || image.size() > devices::kLargestLoopyCartridge ||
                  image.size() % 2 != 0) {
                throw std::runtime_error("a Loopy cartridge has 4K to 16M");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) { insert(image, restored); },
            join_chips),
        debug_(
            cpu_, clock_, [this](std::uint32_t address) { return peek_word(address); }, "SH7021", false),
        bus_([this](std::uint32_t address) { return peek(address); },
             [this](std::uint32_t address, std::uint8_t value) { poke(address, value); }) {
    if (has_mouse_) {
      mouse_buttons_ = {controller_.add_button(kMouseLeft, "Mouse"), controller_.add_button(kMouseRight, "Mouse")};
      mouse_axes_ = {controller_.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse"),
                     controller_.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse")};
    } else {
      for (std::size_t index = 0; index < kContacts.size(); ++index) {
        contacts_[index] = controller_.add_button(kContacts[index].control, "Controls");
      }
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(chip_ram_domain_);
    add_domain(bitmap_domain_);
    add_domain(tile_domain_);
    add_domain(object_domain_);
    add_domain(palette_domain_);
    add_domain(cartridge_ram_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    if (has_seals_) {
      offer<Printer>(printer_);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    take_input(input);
    while (frame_cycle_ < kFrameClocks) {
      if (cpu_.at_instruction()) {
        if (cpu_.next() < Cpu::kRomSize) {
          watch_rom();
        }
        debug_.instruction(cpu_.next(), false);
      }
      cpu_.step();
      advance_clock(static_cast<int>(cpu_.time() - clock_));
    }
    play_to(clock_);
    vdp_.finish_picture();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kSeenWidth = 293; // a pixel is 8/7 as wide as it is high
    const int width = vdp_.wide() ? Rh7500::kWideWidth : Rh7500::kWidth;
    const int lines = vdp_.visible_lines();
    return {vdp_.pixels().data(), width, lines, width, kSeenWidth, lines};
  }

  void put_settings(const SettingsValues& settings) override { volume_ = static_cast<int>(settings.get_int("volume")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("loopy", 1, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      cpu_.sync_state(archive);
      vdp_.sync_state(archive);
      sound_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_vector("cartridge_ram", cartridge_ram_);
      archive.sync("held", held_);
      archive.sync("mouse_held", mouse_held_);
      archive.sync_array("moved", std::span(moved_));
      archive.sync("sensors", sensors_);
      archive.sync("analogue_control", analogue_control_);
      archive.sync("analogue", analogue_);
      archive.sync("port_out", port_out_);
      archive.sync("port_since", port_since_);
      archive.sync("status", status_);
      archive.sync("job_data", job_.data);
      archive.sync("job_palette", job_.palette);
      archive.sync("job_width", job_.width);
      archive.sync("job_height", job_.height);
      archive.sync("job_format", job_.format);
      archive.sync("left", level_[0]);
      archive.sync("right", level_[1]);
    });
  }

  // ---- the processor's side (devices::Sh7021) ----
  std::uint32_t sh7021_read(std::uint32_t address, int bytes) {
    if (area(address) == kPicture) {
      const std::uint32_t word = read_picture(address & 0xFFFFFE);
      if (bytes == 2) {
        return word;
      }
      // On the bus of 8 bits, each byte of a word is its lower one.
      const bool lower = (address & 1) != 0 || (address & kWideBus) == 0;
      return lower ? word & 0xFF : word >> 8;
    }
    if (area(address) == kRam) {
      debug_.ram_access(address & kAddressBits, false);
    }
    return bytes == 2 ? static_cast<std::uint32_t>(peek(address) << 8 | peek(address + 1)) : peek(address);
  }
  void sh7021_write(std::uint32_t address, std::uint32_t value, int bytes) {
    if (area(address) == kPicture) {
      write_picture(address & 0xFFFFFF, value, bytes);
      return;
    }
    if (area(address) == kRam) {
      debug_.ram_access(address & kAddressBits, true);
    }
    if (bytes == 2) {
      poke(address, static_cast<std::uint8_t>(value >> 8));
      poke(address + 1, static_cast<std::uint8_t>(value));
    } else {
      poke(address, static_cast<std::uint8_t>(value));
    }
  }
  int sh7021_clocks(std::uint32_t address, int bytes, bool writes) const {
    constexpr int kOther = 3, kDmaTiles = 2;
    switch (area(address)) {
    case kSaves: // a byte at a time
      return kOther * bytes;
    case kPicture: {
      const std::uint32_t offset = address & 0xFFFFFE;
      return vdp_.access_clocks(offset, writes, cpu_.time()) +
             (writes && is_tile(offset) && cpu_.in_dma() ? kDmaTiles : 0);
    }
    default:
      return kOther;
    }
  }
  std::uint16_t sh7021_pins(int port) const {
    constexpr std::uint16_t kRaster = 0x2000, kCartridge = 0x0100, kPulledUp = 0x008A;
    if (port == 0) {
      return static_cast<std::uint16_t>((cpu_.pin13_low() ? 0 : kRaster) | (rom_.empty() ? 0 : kCartridge));
    }
    return rom_.empty() ? std::uint16_t{0} : kPulledUp;
  }
  void sh7021_sent(int line, std::uint8_t value, std::int64_t time) {
    if (line == 1) {
      play_to(time);
      sound_.receive(value);
    }
  }
  void sh7021_alarm(std::int64_t time) { advance_picture(time); }

private:
  enum Area : unsigned { kRam = 1, kSaves = 2, kPicture = 4, kCartridge = 6, kChipRam = 7 };
  static constexpr std::size_t kRamSize = 0x80000;
  static constexpr std::uint32_t kBoard = 0x5D000;
  static constexpr std::uint32_t kPictureEnd = 0x60000;
  static constexpr std::uint32_t kPanel = 0x80000;
  static constexpr std::uint32_t kPanelEnd = 0xA0000;

  [[nodiscard]] static constexpr unsigned area(std::uint32_t address) { return address >> 24 & 7; }
  [[nodiscard]] static constexpr bool is_tile(std::uint32_t offset) { return offset >= 0x40000 && offset < 0x50000; }

  static std::vector<std::uint8_t> rom(const CoreCreateParams& params, const char* id, std::size_t size) {
    auto data = params.firmware ? params.firmware(id) : std::nullopt;
    if (!data || data->size() != size) {
      throw std::runtime_error("The Loopy needs its two ROMs: the processor's of 32K and the sound chip's of 512K.");
    }
    return std::move(*data);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    start(true);
  }
  void reset_line() override { start(false); }
  void start(bool power) {
    const std::int64_t frame_start = clock_ - frame_cycle_;
    play_to(clock_);
    sound_.reset(clock_);
    vdp_.reset(frame_start); // the picture begins with the frame
    sensors_ = analogue_ = 0;
    analogue_control_ = 0;
    port_out_ = 0;
    port_since_ = clock_;
    status_ = kNoJob;
    if (power) {
      cpu_.power_on(clock_);
    } else {
      cpu_.reset(clock_);
    }
    follow_picture(clock_);
  }
  void insert(std::span<const std::uint8_t> image, bool restored) {
    batteries_.remove();
    rom_ = devices::loopy_in_order(image);
    if (const std::size_t size = devices::loopy_save_size(rom_); !restored || cartridge_ram_.size() != size) {
      cartridge_ram_.assign(size, 0);
    }
    if (!rom_.empty()) {
      batteries_.insert(sha1_hex(std::as_bytes(std::span(rom_))), cartridge_ram_);
    }
    rom_domain_.rebind(std::span(rom_));
    cartridge_ram_domain_.rebind(std::span(cartridge_ram_));
    if (!restored) {
      power_on(); // it goes in with the power off
    }
  }

  // ---- the controller ----
  void take_input(const InputFrame& input) {
    if (has_mouse_) {
      constexpr std::uint16_t kLeft = 0x1000, kRight = 0x4000;
      constexpr int kFarthest = 0x7FF;
      mouse_held_ = static_cast<std::uint16_t>((input.pressed(mouse_buttons_[0]) ? kLeft : 0) |
                                               (input.pressed(mouse_buttons_[1]) ? kRight : 0));
      for (std::size_t index = 0; index < moved_.size(); ++index) {
        moved_[index] = std::clamp(moved_[index] + input.axis(mouse_axes_[index]), -kFarthest, kFarthest);
      }
      return;
    }
    held_ = 0;
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      if (input.pressed(contacts_[index])) {
        held_ = static_cast<std::uint16_t>(held_ | kContacts[index].bit);
      }
    }
  }
  // The port's three words
  std::uint16_t read_controller(unsigned index) {
    constexpr std::uint16_t kMouse = 0x8000, kButtons = 0x5000;
    polled_ = true;
    if (has_mouse_) {
      const auto lines = static_cast<std::uint16_t>((~mouse_held_ & kButtons) | kMouse);
      return static_cast<std::uint16_t>(lines | lines >> 8);
    }
    if (vdp_.scans_pad()) {
      switch (index) {
      case 0:
        return static_cast<std::uint16_t>((held_ & 0x0FFF) | kPadThere);
      case 1:
        return held_ >> 12;
      default:
        return 0;
      }
    }
    // A program that drives the port itself. Only what a pad without a button down answers has been measured.
    if (index != 0) {
      return 0;
    }
    constexpr std::uint16_t kAll = 0x3F, kFirstTwo = 3, kSettled = 0x0100;
    constexpr int kSettles = 3000;
    const bool settled = port_out_ == kAll && cpu_.sample_time() - port_since_ >= kSettles;
    return static_cast<std::uint16_t>(((port_out_ & kFirstTwo) != 0 ? kPadThere : 0) | (settled ? kSettled : 0));
  }
  // How far the mouse has come since the last look, with its buttons beside the first
  std::uint16_t read_movement(std::size_t index) {
    constexpr std::uint16_t kButtons = 0x5000, kDistance = 0x0FFF;
    polled_ = true;
    if (!has_mouse_ || !vdp_.scans_mouse()) {
      return 0;
    }
    const auto distance = static_cast<std::uint16_t>(std::exchange(moved_[index], 0) & kDistance);
    const auto buttons = static_cast<std::uint16_t>(index == 0 ? ~mouse_held_ & kButtons : 0);
    return static_cast<std::uint16_t>(buttons | (vdp_.scans_pad() ? 0 : distance));
  }

  // ---- the board's registers ----
  std::uint16_t read_board(std::uint32_t offset) {
    switch (offset & 0xFFE) {
    case 0x000:
      return static_cast<std::uint16_t>(analogue_ << 6 | analogue_control_);
    case 0x010:
    case 0x012:
    case 0x014:
      return read_controller((offset & 0xF) >> 1);
    case 0x030:
      return sensors_;
    case 0x050:
    case 0x052:
      return read_movement((offset & 2) >> 1);
    default: // the printer's motor and head among them, which can't be read
      return 0;
    }
  }
  void write_board(std::uint32_t offset, std::uint16_t value) {
    constexpr std::uint16_t kSixBits = 0x3F, kLastLine = 0x20;
    switch (offset & 0xFFE) {
    case 0x000:
      analogue_control_ = value & kSixBits;
      break;
    case 0x030:
      sensors_ = static_cast<std::uint16_t>((sensors_ & ~kSensorSwitch) | (value & kSensorSwitch));
      break;
    case 0x054:
      if ((value & ~port_out_ & kLastLine) != 0) {
        port_since_ = cpu_.time();
      }
      port_out_ = value & kSixBits;
      break;
    default:
      break;
    }
  }
  // What the printer's switches say: which kind of stickers, how its mechanism stands, and that the console is Japan's
  void look_at_sensors() {
    constexpr unsigned kKind = 1, kLoaded = 4, kEmpty = 3, kJapan = 1;
    const unsigned found = (has_seals_ ? kKind << 4 | kLoaded << 1 : kEmpty << 1) | kJapan;
    sensors_ = static_cast<std::uint16_t>((sensors_ & kSensorSwitch) | found);
  }
  // A console at a room's warmth: the head's thermometer, its resistance, the wheel for the prints' contrast, and two
  // lines of the cartridge
  void convert() {
    constexpr std::array<std::uint16_t, 5> kReadings = {0x14A, 0x234, 0x205, 0x003, 0x002};
    analogue_ = kReadings[std::min<std::size_t>(analogue_control_ >> 3, kReadings.size() - 1)];
  }

  // ---- the picture ----
  void advance_picture(std::int64_t time) {
    constexpr int kCompared = 12, kThird = 14;
    const Rh7500::Events events = vdp_.run_to(time);
    if (events.pause) {
      cpu_.pulse_nmi(time);
    }
    if (events.compared) {
      cpu_.pulse_pin(kCompared, time);
    }
    if (events.converted) {
      convert();
    }
    if (events.third || (events.converted && vdp_.conversion_interrupts())) {
      cpu_.pulse_pin(kThird, time);
    }
    follow_picture(time);
  }
  void follow_picture(std::int64_t time) {
    if (vdp_.raster_low() != cpu_.pin13_low()) {
      cpu_.set_pin13(vdp_.raster_low(), time);
    }
    cpu_.set_alarm(vdp_.due());
  }
  std::uint16_t read_picture(std::uint32_t offset) {
    if (offset >= kPictureEnd) { // the sound chip's panel can't be read, and a cartridge's chips aren't there
      return 0;
    }
    const std::int64_t time = cpu_.sample_time();
    if (vdp_.due() <= time) {
      advance_picture(time);
    }
    if ((offset & 0xFF000) == kBoard) {
      const std::uint16_t value = read_board(offset);
      vdp_.keep_read(value);
      return value;
    }
    return vdp_.read(offset, time);
  }
  void write_picture(std::uint32_t offset, std::uint32_t value, int bytes) {
    constexpr std::uint32_t kTrigger = 0x58006;
    const std::int64_t time = cpu_.time();
    if (offset >= kPictureEnd) {
      if (offset >= kPanel && offset < kPanelEnd && bytes == 2) {
        constexpr std::uint32_t kKeys = 0xFFF;
        play_to(time);
        sound_.set_panel(static_cast<std::uint16_t>(value & kKeys), time);
      }
      return;
    }
    if (vdp_.due() <= time) {
      advance_picture(time);
    }
    debug_.port_write(offset, static_cast<std::uint8_t>(value));
    if ((offset & 0xFF000) == kBoard) {
      const bool upper = bytes == 1 && (offset & 1) == 0;
      write_board(offset, static_cast<std::uint16_t>(upper ? value << 8 : value));
      return;
    }
    const std::uint32_t even = offset & ~1U;
    if (even == kTrigger && (value & 4) != 0 && (bytes == 2 || (offset & 1) != 0)) {
      look_at_sensors();
    }
    if (bytes == 2) {
      vdp_.write(even, static_cast<std::uint16_t>(value), time);
    } else if (offset >= 0x40000 && offset < 0x52000 && !cpu_.in_dma()) {
      // These have no lines for one byte: the other half is what the bus still has.
      const std::uint32_t bus = cpu_.word_ahead();
      vdp_.write(even,
                 static_cast<std::uint16_t>((offset & 1) != 0 ? (bus & 0xFF00) | value : (bus & 0xFF) | value << 8),
                 time);
    } else {
      vdp_.write_byte(offset, static_cast<std::uint8_t>(value), time);
    }
    follow_picture(time);
  }

  // ---- the sound ----
  void play_to(std::int64_t time) {
    const std::int64_t frame_start = clock_ - frame_cycle_;
    sound_.run_to(time, [this, frame_start](std::int64_t at, std::int32_t left, std::int32_t right) {
      constexpr int kFull = 100;
      const std::array<int, 2> level = {left * volume_ / kFull, right * volume_ / kFull};
      if (level != level_) {
        synth_.add_delta(static_cast<std::uint32_t>(std::clamp<std::int64_t>(at - frame_start, 0, kFrameClocks - 1)),
                         level[0] - level_[0], level[1] - level_[1]);
        level_ = level;
      }
    });
  }

  // ---- the printer ----
  // The mechanism isn't there: the ROM's routine that prints is watched instead. Both ROMs have it, and the one that
  // moves the motor, in the same places.
  void watch_rom() {
    constexpr std::uint32_t kMove = 0x1B76, kMoved = 0x15FA;
    constexpr std::uint32_t kPrint = 0x06D4, kPrinting = 0x06D6, kPrinted = 0x0FD0, kLeave = 0x0FD2;
    switch (cpu_.next()) {
    case kMove:
      cpu_.go_to(kMoved);
      break;
    case kPrint:
      if (has_seals_) {
        look_at_job();
      }
      break;
    case kPrinting:
      if (status_ == kGood) {
        printer_.print(job_, [this](std::uint32_t address) { return peek_word(address); });
      } else if (status_ != kNoJob) {
        cpu_.set_reg(0, static_cast<std::uint32_t>(status_));
        cpu_.go_to(kLeave);
      }
      status_ = kNoJob;
      break;
    case kPrinted:
      if (has_seals_) {
        cpu_.set_reg(0, kGood);
      }
      break;
    default:
      break;
    }
  }
  void look_at_job() {
    const auto word = [this](std::uint32_t address) { return peek_word(address); };
    const auto longword = [&word](std::uint32_t address) { return word(address) << 16 | word(address + 2); };
    constexpr std::size_t kData = 4, kPalette = 5, kSize = 6, kStack = 15;
    constexpr int kFeedsByRaster = 3; // the pin that paces the motor asks for DMA
    const std::uint32_t stack = cpu_.reg(kStack);
    const std::uint32_t size = longword(cpu_.reg(kSize));
    job_ = {longword(cpu_.reg(kData)), longword(cpu_.reg(kPalette)), static_cast<int>(size & 0xFFFF),
            static_cast<int>(size >> 16), peek(longword(stack + 4))};
    if (longword(stack) == 0) {
      status_ = kNoSeals;
    } else if (cpu_.pin_function(13) != kFeedsByRaster) {
      status_ = kJam;
    } else {
      status_ = loopy::SealPrinter::knows(job_) ? kGood : kFailed;
    }
  }

  // ---- memory, as the host sees it too ----
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    constexpr std::uint8_t kNothing = 0xFF;
    const std::uint32_t offset = address & 0xFFFFFF;
    switch (area(address)) {
    case 0:
      return main_rom_[address & (Cpu::kRomSize - 1)];
    case kRam:
      return ram_[address & (kRamSize - 1)];
    case kSaves:
      return cartridge_ram_[address & (cartridge_ram_.size() - 1)];
    case kPicture:
      if (const std::span<const std::uint8_t> memory = picture_memory(offset); !memory.empty()) {
        return memory[offset & (memory.size() - 1)];
      }
      return kNothing;
    case kCartridge:
      return offset < rom_.size() ? rom_[offset] : kNothing;
    case kChipRam:
      return (address & kWideBus) != 0 ? cpu_.ram()[address & (Cpu::kRamSize - 1)] : kNothing;
    default:
      return kNothing;
    }
  }
  [[nodiscard]] std::uint32_t peek_word(std::uint32_t address) const {
    return static_cast<std::uint32_t>(peek(address & ~1U) << 8 | peek(address | 1));
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    const std::uint32_t offset = address & 0xFFFFFF;
    switch (area(address)) {
    case kRam:
      ram_[address & (kRamSize - 1)] = value;
      break;
    case kSaves:
      cartridge_ram_[address & (cartridge_ram_.size() - 1)] = value;
      break;
    case kPicture:
      if (!picture_memory(offset).empty()) {
        vdp_.write_byte(offset, value, clock_);
      }
      break;
    case kChipRam:
      if ((address & kWideBus) != 0) {
        cpu_.ram()[address & (Cpu::kRamSize - 1)] = value;
      }
      break;
    default:
      break;
    }
  }
  [[nodiscard]] std::span<const std::uint8_t> picture_memory(std::uint32_t offset) const {
    if (offset < 0x40000) {
      return vdp_.bitmap();
    }
    if (offset < 0x50000) {
      return vdp_.tiles();
    }
    if (offset < 0x51000) {
      return vdp_.objects();
    }
    return offset < 0x52000 ? vdp_.palette() : std::span<const std::uint8_t>{};
  }

  static constexpr std::uint16_t kSensorSwitch = 0x0100;
  // What the printing routine answers
  static constexpr int kNoJob = -1, kGood = 0, kFailed = 1, kNoSeals = 2, kJam = 4;

  std::vector<std::uint8_t> main_rom_;
  std::vector<std::uint8_t> sound_rom_;
  bool has_mouse_;
  bool has_seals_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::vector<std::uint8_t> cartridge_ram_ = std::vector<std::uint8_t>(devices::loopy_save_size({}));
  Cpu cpu_;
  Rh7500 vdp_;
  Upd937 sound_;

  std::array<std::size_t, kContacts.size()> contacts_{};
  std::array<std::size_t, 2> mouse_buttons_{};
  std::array<std::size_t, 2> mouse_axes_{};
  std::uint16_t held_ = 0;
  std::uint16_t mouse_held_ = 0;
  std::array<int, 2> moved_{};
  std::uint16_t sensors_ = 0;
  std::uint16_t analogue_control_ = 0;
  std::uint16_t analogue_ = 0;
  std::uint16_t port_out_ = 0;
  std::int64_t port_since_ = 0; // that its last line has been high

  loopy::SealPrinter printer_;
  loopy::SealPrinter::Job job_;
  int status_ = kNoJob;

  int volume_ = 75;
  std::array<int, 2> level_{};

  CartridgeBatteries batteries_{"Loopy-cartridges"};
  ImageSlot cartridge_slot_;
  SlotBay bay_;
  ShDebug<Cpu> debug_;
  AddressSpace bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain chip_ram_domain_{"Processor RAM", cpu_.ram()};
  ByteSpanDomain bitmap_domain_{"Bitmap RAM", vdp_.bitmap()};
  ByteSpanDomain tile_domain_{"Tile RAM", vdp_.tiles()};
  ByteSpanDomain object_domain_{"Object RAM", vdp_.objects()};
  ByteSpanDomain palette_domain_{"Palette RAM", vdp_.palette()};
  ByteSpanDomain cartridge_ram_domain_{"Cartridge RAM", std::span<std::uint8_t>(cartridge_ram_)};
  ByteSpanDomain rom_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
};

class LoopyFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"loopy",
                                "",
                                "Loopy",
                                "Casio Loopy",
                                "Vitrine contributors",
                                "Casio's console of 1995, sold to girls in Japan: it prints its pictures as stickers.",
                                "Casio",
                                1995};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Hitachi SH7021 (SH-1), 16 MHz",
         "RH-7500, 256 by 224 dots, 256 of 32768 colours; a colour printer for stickers",
         "NEC uPD937, 32 voices, stereo", "512K, 1K in the processor, 193K for the picture", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("controller", "Controller",
                      "The console has one socket, and Casio sold a mouse for it that some programs can use.", "pad",
                      {{"pad", "Pad"}, {"mouse", "Mouse"}});
      schema.add_bool("seals", "Stickers loaded",
                      "A cassette of stickers is in the printer. What the console prints is kept as a picture.", true);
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
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kMainRom,
         "Loopy processor ROM",
         false, // a free one is shipped
         {{"17542ef275ea8ebeaaddd00d304232c3c355ea25", 0x8000, "hd6437021.lsi302", KnownDump::Status::Ideal},
          {"6c4f7a3d5e1ca5f5d6bd41076c0de87dca4d4b7a", 0x8000, "gloopy_bios.bin", KnownDump::Status::Acceptable}}},
        {kSoundRom,
         "Loopy sound ROM",
         false, // likewise
         {{"99f50be06b083fdb07e08f30b0b26d9037afc869", 0x80000, "hn62434fa.lsi352", KnownDump::Status::Ideal},
          {"eb6d9f0fb14ec01ef2ec2f8b9a4bd5ad58911c37", 0x80000, "gloopy_soundbank.bin",
           KnownDump::Status::Acceptable}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    for (const Contact& contact : kContacts) {
      keys[contact.control] = contact.binding;
    }
    keys[kMouseLeft] = "Mouse Left";
    keys[kMouseRight] = "Mouse Right";
    return keys;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& loopy_factory() {
  static const LoopyFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
