// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Pascal Gervaix
// Derived from: MAME @ 9c3f2240e3 src/mame/hp/hp150.cpp (the memory and port maps, the interrupts and the ROMs)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine, with what MAME
// leaves out from HP's Technical Reference Manual (45625-90001).

#include "cores/hp150/hp150.h"

#include "common/least.h"
#include "cores/hp150/keyboard.h"
#include "cores/hp150/video.h"
#include "cores/shared/amigo_disk_slot.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/i8086_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/tms9914/tms9914.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/rtc/mm58167/mm58167.h"
#include "devices/storage/drives/hp_amigo/amigo_drive.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace emu;
using devices::AmigoDrive;
using hp150::KeyboardProcessor;
using hp150::Video;

constexpr int kClockHz = 8'000'000;
constexpr int kLineClocksNumerator = Video::kDotsPerLine; // of the 25.7715 MHz dots
constexpr int kFrameClocks =
    static_cast<int>(std::int64_t{Video::kDotsPerLine} * Video::kLines * kClockHz / Video::kDotHz);

constexpr std::size_t kLowRomBytes = 0x8000;
constexpr std::size_t kRomBytes = 0x20000;
constexpr std::size_t kSocketBytes = 0x8000;
constexpr std::size_t kSettingsBytes = 0x100;

struct RomSet {
  const char* model;
  const char* id; // its firmware, all five sockets in one name's stem
  const char* label;
  std::array<std::pair<const char*, const char*>, 5> chips; // part number and SHA-1, E0000 first, B0000 last
};
constexpr std::array<RomSet, 2> kRomSets{{
    {"hp150",
     "hp150.d",
     "HP 150",
     {{{"1818-3324", "b956abc45b9aa82486fe0128dec7d29b8de81e47"},
       {"1818-3437", "aebab0fa62b1c5179c43f1260e720a43fe5b3f3e"},
       {"1818-3436", "57ad5c2f27541d35c1843eca0fd6ef01f26debd9"},
       {"1818-3435", "32e7c5aa3819fe95502fd9015a9e38f747a95f57"},
       {"1818-3325", "961203d8cad20abf451dc98f439162b430ff249f"}}}},
    {"hp150ii",
     "hp150.ii",
     "HP 150 II",
     {{{"1818-3952", "0766f8171e8eb08793e2975b15db81573c3e227d"},
       {"1818-3953", "9dc827fdb7b8e4f0bee2a15244113b598bf0fcd5"},
       {"1818-3954", "694e044ecadd26149e0dee736d20a4ad8a084143"},
       {"1818-3955", "cc864bbbdddc8167425f54de6ba43377779331d2"},
       {"1818-3951", "de01d634cbce21e2d0611033606f8a8cddd31ece"}}}},
}};
constexpr const char* kGlyphs = "hp150.characters";
constexpr const char* kSettings = "hp150.settings";

const RomSet& rom_set(const CoreCreateParams& params) {
  return params.sync_settings.get_string("model") == kRomSets[1].model ? kRomSets[1] : kRomSets[0];
}
std::string chip_id(const RomSet& set, std::size_t chip) { return std::string(set.id) + std::to_string(chip + 1); }

std::vector<std::uint8_t> load(const CoreCreateParams& params, const std::string& id, std::size_t bytes) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != bytes) {
    throw std::runtime_error("The HP 150 needs its firmware (" + id + "): see the firmware manager.");
  }
  return std::move(*data);
}

MediaSlot floppy_slot(const char* number) {
  return {std::string("disk") + number, std::string("Disk drive ") + number, AmigoDiskSlot::floppy_extensions()};
}
MediaSlot hard_disk_slot() { return {"harddisk", "Hard disk", {"hpi", "img"}}; }

class Hp150 final : public MachineBase, private OnScreenKeyboard, private DriveLight, private SaveRam {
public:
  using Unit = I8086Unit<Hp150, false>;

  explicit Hp150(const CoreCreateParams& params)
      : MachineBase("HP 150", kClockHz, kFrameClocks), ram_(std::stoul(params.sync_settings.get_string("ram")) * 1024),
        rom_(kRomBytes), low_rom_(load(params, chip_id(rom_set(params), 4), kLowRomBytes)),
        video_(load(params, kGlyphs, Video::kGlyphBytes)), keyboard_(controller_, hp150::keyboard_rows()),
        keys_(kClockHz), clock_start_(params.sync_settings.get_string("rtc_start")),
        has_hard_disk_(params.sync_settings.get_string("drives") == "9133xv"),
        floppies_(has_hard_disk_ ? 2 : 0, has_hard_disk_ ? kSingleFloppy : AmigoDrive::Model{}),
        slots_{{{floppies_, 0, floppy_slot("1")}, {floppies_, 1, floppy_slot("2")}, {hard_disk_, 0, hard_disk_slot()}}},
        unit_(*this) {
    for (std::size_t chip = 0; chip < kRomBytes / kSocketBytes; ++chip) {
      const auto data = load(params, chip_id(rom_set(params), chip), kSocketBytes);
      std::ranges::copy(data, rom_.begin() + static_cast<std::ptrdiff_t>(chip * kSocketBytes));
    }
    if (const auto kept = params.firmware ? params.firmware(kSettings) : std::nullopt;
        kept && kept->size() == settings_.size()) {
      std::ranges::copy(*kept, first_settings_.begin());
    }
    settings_ = first_settings_;

    touch_ = controller_.add_button("Touch", "Touch screen");
    touch_x_ = controller_.add_axis("Touch X", {0, Video::kWidth - 1, Video::kWidth / 2}, "Touch screen");
    touch_y_ = controller_.add_axis("Touch Y", {0, Video::kHeight - 1, Video::kHeight / 2}, "Touch screen");
    add_power_buttons();

    if (has_hard_disk_) {
      bay_.attach(slots_[2]);
      bay_.attach(slots_[0]);
    } else {
      bay_.attach(slots_[0]);
      bay_.attach(slots_[1]);
    }
    serial_.set_receive_fifo(true);
    serial_.set_upd7201(true);

    ram_domain_.rebind(ram_);
    text_domain_.rebind(video_.text());
    graphics_domain_.rebind(video_.graphics());
    rom_domain_.rebind(rom_);
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(text_domain_);
    add_domain(graphics_domain_);
    add_domain(rom_domain_);
    offer_debugger(unit_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveLight>(*this);
    offer<SaveRam>(*this);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    const std::int64_t end = clock_ - frame_cycle_ + frame_cycles_;
    unit_.run(end);
    run_to(unit_.now());
    const std::uint64_t transfers = floppies_.transfers() + hard_disk_.transfers();
    light_ = transfers != transfers_;
    transfers_ = transfers;
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    if (settings.get_string("monitor") == "white") {
      video_.set_ink(0xFFE8F0F0, 0xFF979C9C);
    } else {
      video_.set_ink(0xFF56FF76, 0xFF38A64D);
    }
  }

  void sync_state(StateArchive& archive) override {
    archive.section("Hp150", 1, [&] {
      sync_base(archive);
      unit_.sync_state(archive);
      archive.sync_vector("ram", ram_);
      archive.sync_array("settings", std::span(settings_));
      video_.sync_state(archive);
      keys_.sync_state(archive);
      interrupts_.sync_state(archive);
      serial_.sync_state(archive);
      rtc_.sync_state(archive);
      bus_chip_.sync_state(archive);
      if (has_hard_disk_) {
        slots_[2].sync_state(archive);
        hard_disk_.sync_state(archive);
      } else {
        slots_[1].sync_state(archive);
      }
      slots_[0].sync_state(archive);
      floppies_.sync_state(archive);
      archive.sync("line", line_);
      archive.sync("frame_start", frame_start_);
      archive.sync("rtc_time", rtc_time_);
      archive.sync("baud_rates", baud_rates_);
      archive.sync_array("bit_parts", std::span(bit_parts_));
      archive.sync("transfers", transfers_);
      archive.sync("light", light_);
      archive.sync("speaker", speaker_);
      archive.sync("speaker_edge", speaker_edge_);
      if (archive.is_reading()) {
        update_lines();
        unit_.settle();
      }
    });
  }

  // ---- the board, as the 8088 sees it ----
  std::uint16_t read_memory(std::uint32_t address, bool) {
    if (address < ram_.size()) [[likely]] {
      return ram_[address];
    }
    if (address >= kRomStart) [[likely]] {
      return rom_[address - kRomStart];
    }
    if (is_video(address)) {
      const std::uint8_t value = video_.read(address % kVideoImage);
      update_lines();
      return value;
    }
    return peek(address);
  }
  void write_memory(std::uint32_t address, std::uint16_t value, bool) {
    poke(address, static_cast<std::uint8_t>(value));
    if (is_video(address)) {
      update_lines();
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomStart) {
      return rom_[address - kRomStart];
    }
    if (is_video(address)) {
      return video_.peek(address % kVideoImage);
    }
    if (is_graphics(address)) {
      return const_cast<Video&>(video_).graphics()[address % Video::kGraphicsBytes];
    }
    if (address >= kLowRomStart && address < kLowRomStart + kLowRomBytes) {
      return low_rom_[address - kLowRomStart];
    }
    if (address >= kSettingsStart && address < kSettingsStart + kSettingsBytes) {
      return static_cast<std::uint8_t>(settings_[address - kSettingsStart] | 0xF0);
    }
    return 0xFF;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (is_video(address)) {
      video_.write(address % kVideoImage, value);
    } else if (is_graphics(address)) {
      video_.graphics()[address % Video::kGraphicsBytes] = value;
    } else if (address >= kSettingsStart && address < kSettingsStart + kSettingsBytes) {
      settings_[address - kSettingsStart] = value & 0x0F;
    }
  }
  // The display's memories are shared with its chips, a character at a time: about two clocks.
  [[nodiscard]] static int memory_wait(std::uint32_t address) {
    return is_video(address) || is_graphics(address) ? 2 : 0;
  }
  // Two clocks for the HP-IB chip, the keyboard's and the baud rates', nine for the clock.
  [[nodiscard]] static int io_wait(std::uint16_t port) {
    port &= kPorts;
    return port >= 0x40 && port < 0x60 ? 9 : port >= 0x04 && port < 0x10 ? 2 : (port & 0xFE) == 0x18 ? 2 : 0;
  }
  std::uint16_t read_io(std::uint16_t port, bool) {
    const std::uint8_t value = read_port(port & kPorts);
    update_lines();
    return value;
  }
  void write_io(std::uint16_t port, std::uint16_t value, bool) {
    write_port(port & kPorts, static_cast<std::uint8_t>(value));
    update_lines();
  }
  // Each of the two cycles of an acknowledge; the second has the vector.
  std::uint8_t acknowledge_interrupt() {
    const std::uint8_t vector = interrupts_.inta();
    update_lines();
    return vector;
  }

  void run_to(std::int64_t now) {
    while (line_time(line_) <= now) {
      reach(line_time(line_));
      run_devices();
      video_.start_line(line_);
      run_clock_chip();
      run_serial();
      if (++line_ == Video::kLines) {
        line_ = 0;
        ++frame_start_;
      }
    }
    reach(now);
    run_devices();
    update_lines();
  }
  [[nodiscard]] std::int64_t next_event() const {
    return std::max(clock_ + 1,
                    least(line_time(line_), bus_chip_.next_event(), keys_.next_event(), next_speaker_edge()));
  }

private:
  // The floppy drive beside the hard disk.
  static constexpr AmigoDrive::Model kSingleFloppy{{0x01, 0x04}, 1};

  static constexpr std::uint32_t kLowRomStart = 0xB0000;
  static constexpr std::uint32_t kSettingsStart = 0xBC000;
  static constexpr std::uint32_t kGraphicsStart = 0xC0000;
  static constexpr std::uint32_t kVideoStart = 0xD0000;
  static constexpr std::uint32_t kRomStart = 0xE0000;
  static constexpr std::uint32_t kVideoImage = 0x4000;
  static constexpr std::uint16_t kPorts = 0xFF;

  // The 8259's inputs.
  enum Request : std::uint8_t { kRetrace = 0, kSerial = 1, kUnused = 2, kKeys = 3, kPrinter = 4, kHpib = 5, kRtc = 7 };

  [[nodiscard]] static constexpr bool is_video(std::uint32_t address) {
    return address >= kVideoStart && address < kRomStart;
  }
  [[nodiscard]] static constexpr bool is_graphics(std::uint32_t address) {
    return address >= kGraphicsStart && address < kVideoStart;
  }

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    video_.power_on();
    keys_.power_on();
    rtc_ = {};
    rtc_time_ = 0;
    rtc_.start(clock_start_);
    floppies_.reset();
    hard_disk_.reset();
    baud_rates_ = 0;
    bit_parts_ = {};
    reset_line();
  }
  void reset_line() override {
    interrupts_.reset();
    serial_.reset();
    for (const int port : {0, 1}) { // no cable
      serial_.set_cts(port, false);
      serial_.set_dcd(port, false);
    }
    bus_chip_.reset();
    settle_bus();
    unit_.reset();
    update_lines();
  }

  // ---- time ----
  [[nodiscard]] std::int64_t line_time(int line) const {
    return (frame_start_ * Video::kLines + line) * kLineClocksNumerator * kClockHz / Video::kDotHz;
  }
  void reach(std::int64_t now) {
    run_speaker(now);
    advance_clock(static_cast<int>(now - clock_));
  }
  void run_devices() {
    if (bus_chip_.next_event() <= clock_) {
      bus_chip_.run_to(clock_);
      settle_bus();
    }
    bus_chip_.run_to(clock_);
    keys_.run_to(clock_);
  }
  void run_clock_chip() {
    const std::int64_t microseconds = clock_ / (kClockHz / 1'000'000);
    rtc_.advance(microseconds - rtc_time_);
    rtc_time_ = microseconds;
  }

  void sample(const InputFrame& input) {
    constexpr int kTextLeft = 54, kTextTop = 5, kTouchWidth = 36, kTouchHeight = 14;
    keyboard_.sample(input);
    KeyboardProcessor::Lines lines{};
    for (std::size_t line = 0; line < lines.size(); ++line) {
      lines[line] = static_cast<std::uint8_t>(keyboard_.line(line));
    }
    keys_.set_keys(lines, clock_);
    if (input.pressed(touch_)) {
      const int column = (input.axis(touch_x_) - kTextLeft) / kTouchWidth;
      const int row = (input.axis(touch_y_) - kTextTop) / kTouchHeight;
      keys_.set_touch(std::clamp(row, 0, KeyboardProcessor::kTouchRows - 1),
                      std::clamp(column, 0, KeyboardProcessor::kTouchColumns - 1));
    } else {
      keys_.set_touch(-1, -1);
    }
    polled_ = keys_.scanning();
    if (keys_.take_reset()) {
      reset_line();
    }
    update_lines();
    unit_.settle();
  }

  void update_lines() {
    interrupts_.set_request(kRetrace, video_.interrupt());
    interrupts_.set_request(kSerial, serial_.interrupt_request());
    interrupts_.set_request(kUnused, true);
    interrupts_.set_request(kKeys, keys_.interrupt());
    interrupts_.set_request(kHpib, bus_chip_.interrupt());
    interrupts_.set_request(kRtc, rtc_.interrupt());
    unit_.cpu().set_intr(interrupts_.interrupt());
  }

  // ---- HP-IB: everybody hears everybody until nobody changes a line ----
  [[nodiscard]] static devices::HpibLines join(const devices::HpibLines& a, const devices::HpibLines& b) {
    return {static_cast<std::uint8_t>(a.dio & b.dio),
            a.atn && b.atn,
            a.eoi && b.eoi,
            a.dav && b.dav,
            a.nrfd && b.nrfd,
            a.ndac && b.ndac,
            a.ifc && b.ifc,
            a.ren && b.ren,
            a.srq && b.srq};
  }
  void settle_bus() {
    const devices::HpibLines nobody;
    constexpr int kEnough = 64;
    for (int round = 0; round < kEnough; ++round) {
      const devices::HpibLines chip = bus_chip_.lines();
      const devices::HpibLines floppies = floppies_.lines();
      const devices::HpibLines hard_disk = has_hard_disk_ ? hard_disk_.lines() : nobody;
      floppies_.update(join(chip, hard_disk));
      if (has_hard_disk_) {
        hard_disk_.update(join(chip, floppies_.lines()));
      }
      bus_chip_.update(join(floppies_.lines(), has_hard_disk_ ? hard_disk_.lines() : nobody));
      if (chip == bus_chip_.lines() && floppies == floppies_.lines() &&
          (!has_hard_disk_ || hard_disk == hard_disk_.lines())) {
        break;
      }
    }
  }

  // ---- ports ----
  // The chip's address pins are crossed.
  static constexpr std::array<std::uint8_t, 8> kHpibRegister{1, 5, 3, 7, 0, 4, 2, 6};
  static constexpr std::uint8_t kFloating = 0xFF;

  std::uint8_t read_port(int port) {
    if (port < 0x04) {
      return serial_.read(port >> 1, (port & 1) != 0);
    }
    if (port < 0x0C) {
      const std::uint8_t value = bus_chip_.read(kHpibRegister[static_cast<std::size_t>(port - 4)]);
      settle_bus();
      return value;
    }
    if (port >= 0x40 && port < 0x60) {
      return rtc_.read(port - 0x40);
    }
    switch (port) {
    case 0x10:
    case 0x11:
      return interrupts_.read(port & 1);
    case 0x14:
      return 0x10; // the modem's lines, with nothing on either port
    case 0x16:
      return 0xF0;
    case 0x18:
      return keys_.read_data();
    case 0x19:
      return keys_.status();
    case 0x30:
      return 0; // no printer in the lid
    default:
      return kFloating;
    }
  }
  void write_port(int port, std::uint8_t value) {
    if (port < 0x04) {
      serial_.write(port >> 1, (port & 1) != 0, value);
    } else if (port < 0x0C) {
      bus_chip_.write(kHpibRegister[static_cast<std::size_t>(port - 4)], value);
      settle_bus();
    } else if (port >= 0x40 && port < 0x60) {
      rtc_.write(port - 0x40, value);
    } else if (port == 0x0C) {
      baud_rates_ = value;
    } else if (port == 0x10 || port == 0x11) {
      interrupts_.write(port & 1, value);
    } else if (port == 0x19) {
      keys_.command(value, clock_);
      if (keys_.take_reset()) {
        reset_line();
      }
    }
  }

  // The two serial ports have nothing on them: what is sent only takes its time.
  void run_serial() {
    constexpr std::array<int, 16> kRates{50,   75,   110,  135,  150,  300,  600,  1200,
                                         1800, 2000, 2400, 3600, 4800, 7200, 9600, 19200};
    constexpr int kClocksABit = 16;
    constexpr int kLineHz = Video::kDotHz / Video::kDotsPerLine;
    for (const int port : {0, 1}) {
      if (serial_.tx_busy(port)) {
        int& part = bit_parts_[static_cast<std::size_t>(port)];
        part += kRates[static_cast<std::size_t>(baud_rates_ >> (port * 4) & 0x0F)] * kClocksABit;
        for (; part >= kLineHz; part -= kLineHz) {
          serial_.clock(port);
        }
      }
    }
  }

  // ---- sound: a square wave while the keyboard's processor makes one ----
  [[nodiscard]] std::int64_t next_speaker_edge() const {
    return keys_.tone() != 0 ? speaker_edge_ : std::numeric_limits<std::int64_t>::max();
  }
  void run_speaker(std::int64_t now) {
    if (keys_.tone() == 0) {
      set_speaker(0);
      speaker_edge_ = now;
      return;
    }
    while (speaker_edge_ <= now) {
      constexpr int kLevel = 60; // for each percent
      set_speaker(speaker_ > 0 ? -kLevel : kLevel);
      speaker_edge_ += kClockHz / (2 * keys_.tone());
    }
  }
  void set_speaker(int level) {
    if (level != speaker_) {
      const int change = (level - speaker_) * volume_;
      synth_.add_delta(sound_time(), change, change);
      speaker_ = level;
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] bool light_on() const override { return light_; }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }
  [[nodiscard]] std::string save_ram_name() const override { return "HP150-settings"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return {settings_.begin(), settings_.end()}; }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.size() == settings_.size()) {
      std::ranges::copy(data, settings_.begin());
    } else {
      settings_ = first_settings_;
    }
  }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> low_rom_;
  std::array<std::uint8_t, kSettingsBytes> first_settings_{};
  std::array<std::uint8_t, kSettingsBytes> settings_{}; // four bits each, kept by a battery
  Video video_;
  MatrixKeyboard keyboard_;
  KeyboardProcessor keys_;
  devices::I8259 interrupts_;
  devices::Z80Dart serial_;
  devices::Mm58167 rtc_;
  const std::string clock_start_;
  devices::Tms9914 bus_chip_{2};
  const bool has_hard_disk_;
  AmigoDrive floppies_;
  AmigoDrive hard_disk_{0, AmigoDrive::kHp9133xv};
  std::array<AmigoDiskSlot, 3> slots_;
  SlotBay bay_;
  Unit unit_;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain text_domain_{"Display RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain graphics_domain_{"Graphics RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}};

  std::size_t touch_ = 0;
  std::size_t touch_x_ = 0;
  std::size_t touch_y_ = 0;
  int line_ = 0;                 // the next to come
  std::int64_t frame_start_ = 0; // its frame, in the picture's own count
  std::int64_t rtc_time_ = 0;    // microseconds
  std::uint8_t baud_rates_ = 0;
  std::array<int, 2> bit_parts_{}; // of a pulse of each port's clock, in the line's rate
  std::uint64_t transfers_ = 0;
  bool light_ = false;
  int volume_ = 0;
  int speaker_ = 0;
  std::int64_t speaker_edge_ = 0;
};

class Hp150Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"hp150",
                                "",
                                "HP 150",
                                "HP 150",
                                "Vitrine contributors",
                                "Hewlett-Packard's computer of 1983 with a touch screen: a finger in front of the "
                                "picture breaks beams of infra-red light. It has an 8088 and MS-DOS, but its own ROMs, "
                                "terminal and graphics, so it takes programs made for it and not the IBM PC's.",
                                "Hewlett-Packard",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"hp150", "Intel 8088, 8 MHz; Intel 8041A for the keyboard and the touch screen",
         "SMC CRT9007 and HP's own chip, 80x27 characters and 512x390 dots, green", "a beeper",
         "256K, up to 640K, 160K ROM", "3.5\" floppy disks and a hard disk on HP-IB"},
        {"hp150ii", "Intel 8088, 8 MHz; Intel 8041A for the keyboard and the touch screen",
         "SMC CRT9007 and HP's own chip, 80x27 characters and 512x390 dots, green", "a beeper",
         "256K, up to 640K, 160K ROM", "3.5\" floppy disks and a hard disk on HP-IB"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The 150 II of 1985 has later ROMs. Its touch screen was an extra; here it has it.", "hp150",
                      {{"hp150", "HP 150"}, {"hp150ii", "HP 150 II"}});
      schema.add_enum("ram", "Memory",
                      "One memory board fits beside the 256K on the board. Windows needs more than those.", "640",
                      {{"256", "256K"}, {"384", "384K"}, {"512", "512K"}, {"640", "640K"}});
      schema.add_enum("drives", "Disk drives",
                      "The 9121D has two floppy disk drives. The 9133XV has a hard disk of 14.5 MB, from which the "
                      "computer starts, and one floppy disk drive.",
                      "9121",
                      {{"9121", "9121D: two floppy drives"}, {"9133xv", "9133XV: a hard disk and a floppy drive"}});
      schema.add_string("rtc_start", "Clock start", "The date and time when the power comes on (YYYY-MM-DD HH:MM:SS).",
                        "1984-05-01 10:00:00");
      return schema;
    }();
    return kSync;
  }
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "");
    presets.push_back({"hp150-hard-disk",
                       "HP 150 with a hard disk",
                       "The 9133XV: a hard disk of 14.5 MB and one floppy disk drive.",
                       {{"drives", std::string("9133xv")}}});
    return presets;
  }
  [[nodiscard]] std::vector<std::string> check(const SettingsValues& sync) const override {
    if (!devices::Mm58167().start(sync.get_string("rtc_start"))) {
      return {"The clock's start must be a date and time, such as 1984-05-01 10:00:00."};
    }
    return {};
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettingsSchema = [] {
      SettingsSchema schema;
      schema.add_enum("monitor", "Screen", "Its screen was green.", "green", {{"green", "Green"}, {"white", "White"}});
      schema.add_int("volume", "Beeper volume", "", 50, 0, 100);
      return schema;
    }();
    return kSettingsSchema;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      constexpr std::array<const char*, 5> kPlaces{"E0000", "E8000", "F0000", "F8000", "B0000"};
      std::vector<FirmwareRequirement> list;
      for (const RomSet& set : kRomSets) {
        for (std::size_t chip = 0; chip < set.chips.size(); ++chip) {
          const std::string label =
              std::string(set.label) + " ROM " + set.chips[chip].first + " (" + kPlaces[chip] + ")";
          list.push_back(
              {chip_id(set, chip), label, &set == &kRomSets.front(), {{set.chips[chip].second, kSocketBytes, label}}});
        }
      }
      list.push_back({kGlyphs,
                      "HP 150 character ROM 1818-3328",
                      true,
                      {{"75d0f282d5776486d9e33af9485611f76aab9f62", Video::kGlyphBytes, "HP 150 characters"}}});
      list.push_back({kSettings,
                      "HP 150 settings memory, as HP's defaults",
                      false,
                      {{"08d59127d42324be257dd1c150e15425a3c8dba7", kSettingsBytes, "HP 150 default settings"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(hp150::keyboard_rows());
    bindings["Touch"] = "Mouse Left";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Hp150>(params);
  }
};

} // namespace

const emu::CoreFactory& hp150_factory() {
  static const Hp150Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
