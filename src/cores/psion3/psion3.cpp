// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Nigel Barnes
// Derived from: MAME @ db241df3f0
//               src/mame/psion/psion3.cpp, psion3a.cpp, siena.cpp, workabout.cpp, psionhc.cpp and mc400.cpp (what
//   is wired to what), src/devices/machine/psion_condor.cpp and src/devices/sound/psion_codec.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Psion's 16-bit computers, which all run its system EPOC and its programming language OPL: the MC laptops (1989), the
// HC handhelds (1991), the Series 3 pocket computers with a keyboard and a window system (1991 to 1998), the Siena and
// the Workabouts. Each is an 8086 or V30, Psion's own chips (asic12.h, asic9.h), memory, and disks without moving parts
// on a serial bus (serial_bus.h). What is written to memory stays there: the battery keeps it, and the whole machine
// with it. See docs/psion3.md.

#include "cores/psion3/psion3.h"

#include "cores/psion3/asic12.h"
#include "cores/psion3/asic9.h"
#include "cores/psion3/disk_slot.h"
#include "cores/psion3/keyboard.h"
#include "cores/psion3/models.h"
#include "cores/psion3/serial_bus.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/x86_debug.h"
#include "devices/cpu/i8086/i8086.h"
#include "devices/cpu/v30/v30.h"
#include "devices/nvram/nmc93c46/nmc93c46.h"
#include "devices/sound/pcd3311/pcd3311.h"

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
#include <type_traits>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::x86::BusCycle;
using psion3::Board;
using psion3::DiskImage;
using psion3::Pages;

constexpr int kFramesPerSecond = 60;
constexpr std::uint32_t kAddressMask = 0xFFFFF;
constexpr std::size_t kMostDrives = 4;
constexpr std::size_t kFittedDrives = 2; // those that a setting puts a new disk in
constexpr const char* kFittedSettings[kFittedDrives] = {"disk_a", "disk_b"};
constexpr const char* kSlotIds[kMostDrives] = {"a", "b", "c", "d"};

std::vector<std::uint8_t> load_firmware(const CoreCreateParams& params, const psion3::Chip& chip) {
  auto rom = params.firmware ? params.firmware(chip.firmware) : std::nullopt;
  if (!rom || rom->size() != chip.size) {
    throw std::runtime_error(std::string("The Psion needs its firmware (") + chip.firmware +
                             "): see the firmware manager.");
  }
  return std::move(*rom);
}

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const psion3::Rom& rom) {
  std::vector<std::uint8_t> bytes;
  if (rom.interleaved) {
    const auto low = load_firmware(params, rom.chips.at(0));
    const auto high = load_firmware(params, rom.chips.at(1));
    bytes.reserve(2 * low.size());
    for (std::size_t at = 0; at < low.size(); ++at) {
      bytes.push_back(low[at]);
      bytes.push_back(high[at]);
    }
    return bytes;
  }
  for (const psion3::Chip& chip : rom.chips) {
    const auto part = load_firmware(params, chip);
    for (int copy = 0; copy < chip.times; ++copy) {
      bytes.insert(bytes.end(), part.begin(), part.end());
    }
  }
  return bytes;
}

std::optional<DiskImage> disk_from_setting(const std::string& kind) {
  constexpr std::size_t k1K = 1024;
  if (kind == "ram128") {
    return DiskImage::new_ram(128 * k1K);
  }
  if (kind == "ram512") {
    return DiskImage::new_ram(512 * k1K);
  }
  if (kind == "ram1024") {
    return DiskImage::new_ram(1024 * k1K);
  }
  return std::nullopt;
}

// What the serial port's chip of the last machines says while nothing is connected.
std::uint8_t idle_serial_chip(std::uint16_t port) {
  constexpr std::uint8_t kSenderEmpty = 0x40;
  constexpr std::uint8_t kQueuesEmpty = 0x03;
  switch ((port >> 1) & 0x0F) {
  case 0x05:
    return kSenderEmpty;
  case 0x0E:
    return kQueuesEmpty;
  default:
    return 0;
  }
}

int from_a_law(std::uint8_t byte) {
  constexpr int kEvenBits = 0x55;
  const int data = byte ^ kEvenBits;
  const int segment = (data >> 4) & 7;
  int value = (data & 0x0F) << 4;
  value += segment == 0 ? 0x008 : 0x108;
  if (segment > 1) {
    value <<= segment - 1;
  }
  return (data & 0x80) != 0 ? value : -value;
}

// The processor's side of the machine.
template <class Machine>
struct Link {
  Machine* machine_;
  bool second_acknowledge_ = false;

  void bus_start(BusCycle /*kind*/, std::uint32_t /*address*/, bool /*word*/) {}
  bool ready() { return true; }
  std::uint16_t bus_read(BusCycle kind, std::uint32_t address, bool word) {
    if (kind == BusCycle::kInterruptAcknowledge) {
      second_acknowledge_ = !second_acknowledge_;
      return second_acknowledge_ ? std::uint16_t{0xFF} : machine_->vector();
    }
    return kind == BusCycle::kIoRead ? machine_->in(address, word) : machine_->read(address, word);
  }
  void bus_write(BusCycle kind, std::uint32_t address, std::uint16_t value, bool word) {
    if (kind == BusCycle::kIoWrite) {
      machine_->out(address, value, word);
    } else {
      machine_->write(address, value, word);
    }
  }
  void tick() { machine_->tick(); }
  void instruction_start(std::uint16_t /*segment*/, std::uint16_t /*offset*/, bool interrupt) {
    machine_->debug_.instruction(interrupt);
  }
};

template <class L>
using V30 = devices::NecV30<L, true>;
template <class L>
using I8086 = devices::I808x<L, true>;

template <template <class> class CpuOf, class Chips>
class Psion3 final : public MachineBase, private OnScreenKeyboard, private SaveRam {
  friend struct Link<Psion3>;
  using Cpu = CpuOf<Link<Psion3>>;
  static constexpr bool kOneChip = std::is_same_v<Chips, psion3::Asic9>;

public:
  Psion3(const CoreCreateParams& params, const psion3::Model& model)
      : MachineBase("Psion Series 3", model.clock_hz, model.clock_hz / kFramesPerSecond), model_(model),
        rom_(load_rom(params, psion3::find_rom(model, params.sync_settings.get_string("rom")))), ram_(model.ram, 0),
        keyboard_(controller_, model.keyboard),
        chips_(make_chips(psion3::Surroundings{ram_, rom_, keyboard_, bus_}, model)), link_{this}, cpu_(link_),
        power_(model.board == Board::Laptop ? psion3::PowerSupply::Kind::Asic5 : psion3::PowerSupply::Kind::Asic3),
        debug_(
            cpu_, [this](std::uint32_t address) { return peek(address & kAddressMask); },
            model.board == Board::Laptop ? devices::X86Isa::k8086 : devices::X86Isa::kV20,
            model.board == Board::Laptop ? "8086" : "V30") {
    const auto& sync = params.sync_settings;
    save_name_ =
        "Psion-" + std::string(model.id) + "-" + std::string(psion3::find_rom(model, sync.get_string("rom")).version);
    fit_disks(params);
    attach_drives();

    if (model.board == Board::Laptop) {
      touch_ = controller_.add_button("Touch", "Touchpad");
      touch_x_ = controller_.add_axis("Touch X", {0, model.width - 1, model.width / 2}, "Touchpad");
      touch_y_ = controller_.add_axis("Touch Y", {0, model.height - 1, model.height / 2}, "Touchpad");
    }
    add_power_buttons();
    pixels_.assign(static_cast<std::size_t>(model.width * model.height), 0);

    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<SaveRam>(*this);
    offer_debugger(debug_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(rom_domain_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    while (frame_cycle_ < frame_cycles_) {
      step();
    }
    polled_ = chips_.take_keys_read() || !chips_.display_on(); // off, it waits for a key
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), model_.width, model_.height, model_.width, model_.width, model_.height, 1};
  }

  void put_settings(const SettingsValues& settings) override { volume_ = static_cast<int>(settings.get_int("volume")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    sync_machine(archive);
    for (auto& slot : slots_) {
      slot->sync_state(archive);
    }
    if (archive.is_reading()) {
      find_disks();
    }
  }

private:
  static Chips make_chips(const psion3::Surroundings& around, const psion3::Model& model) {
    if constexpr (kOneChip) {
      return Chips(around, model.board == Board::WorkaboutMx || model.id == "3mx");
    } else {
      return Chips(around, model.board == Board::Laptop, model.two_panels() ? 2 : 1);
    }
  }

  // ---- disks ----
  void fit_disks(const CoreCreateParams& params) {
    for (std::size_t drive = 0; drive < std::min<std::size_t>(kFittedDrives, model_.drives); ++drive) {
      const std::string kind = params.sync_settings.get_string(kFittedSettings[drive]);
      fitted_[drive] = disk_from_setting(kind);
      save_name_ += "-" + kind;
    }
    if (model_.fitted != nullptr && params.firmware) {
      auto& place = fitted_[static_cast<std::size_t>(model_.fitted_drive)];
      auto bytes = params.firmware(model_.fitted);
      if (!place && bytes && DiskImage::fits(bytes->size())) {
        place = DiskImage::from_file(std::move(*bytes));
      }
    }
  }

  // Which of the bus's channels each door is on.
  [[nodiscard]] std::size_t channel_of(std::size_t drive) const {
    constexpr std::size_t kSienaBox = 4;
    switch (model_.board) {
    case Board::Three:
      return 1 - drive;
    case Board::Siena:
      return kSienaBox;
    case Board::Workabout:
    case Board::WorkaboutMx:
      return drive;
    default:
      return drive + 1;
    }
  }
  void attach_drives() {
    if (!kOneChip && model_.board != Board::FirstThree) {
      bus_.attach(0, power_);
    }
    for (std::size_t drive = 0; drive < static_cast<std::size_t>(model_.drives); ++drive) {
      const std::string letter(1, static_cast<char>('A' + drive));
      slots_.push_back(std::make_unique<psion3::DiskSlot>(
          MediaSlot{kSlotIds[drive], "Solid State Disk " + letter + ":", {"bin", "rom"}, true},
          [this](bool opened) { disks_changed(opened); }));
      bay_.attach(*slots_.back());
      bus_.attach(channel_of(drive), drives_[drive]);
    }
  }
  void find_disks() {
    for (std::size_t drive = 0; drive < slots_.size(); ++drive) {
      DiskImage* disk = slots_[drive]->disk();
      if (disk == nullptr && fitted_[drive]) {
        disk = &*fitted_[drive];
      }
      drives_[drive].insert(disk);
    }
  }
  // The machine only looks at its disks again once somebody has opened a door.
  void disks_changed(bool opened) {
    find_disks();
    if (opened) {
      open_clocks_ = clock_hz_ / 5;
      chips_.set_doors(true);
    }
  }

  // ---- power ----
  // Both batteries out and in again: the memory is lost. (All zeros would look to the MC and the HC like their own.)
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0xFF});
    open_clocks_ = 0;
    chips_.set_doors(false);
    link_ = {this};
    cpu_.power_on();
    reset_line();
  }
  // The button in a hole at the back. The memory stays, but the system starts afresh.
  void reset_line() override {
    chips_.reset();
    power_.reset();
    tones_.reset();
    for (auto& drive : drives_) {
      drive.reset();
    }
    link_.second_acknowledge_ = false;
    beat_ = 0;
    nmi_clocks_ = 0;
    halted_clocks_ = 0;
    cpu_.reset();
    find_disks();
    lines_changed();
    sound_changed();
  }

  void sample(const InputFrame& input) {
    keyboard_.sample(input);
    if constexpr (kOneChip) {
      chips_.set_wake_key(keyboard_.wakes() || keyboard_.on());
    } else {
      chips_.set_on_key(keyboard_.on() && !on_held_);
    }
    on_held_ = keyboard_.on();
    if (model_.board == Board::Laptop) {
      touched_ = input.pressed(touch_);
      touch_at_ = {input.axis(touch_x_), input.axis(touch_y_)};
    }
    lines_changed();
  }

  // ---- the clock ----
  void step() {
    constexpr int kSettled = 32;
    if (!cpu_.halted()) {
      halted_clocks_ = 0;
    } else if (++halted_clocks_ > kSettled && nmi_clocks_ == 0 && !chips_.interrupt() && !chips_.busy()) {
      sleep();
      return;
    }
    cpu_.step();
  }
  // It halts whenever it has nothing to do, which is nearly always, and only a timer or a key ends that: straight on to
  // the timers' next beat.
  void sleep() {
    const int clocks = (clock_hz_ - beat_ + psion3::kBeatHz - 1) / psion3::kBeatHz;
    halted_clocks_ = 1 << 8;
    advance_clock(clocks);
    beat_ += clocks * psion3::kBeatHz - clock_hz_;
    beat();
  }
  void tick() {
    advance_clock(1);
    if (chips_.busy()) {
      chips_.clock();
      cpu_.set_busy(chips_.busy());
    }
    if (nmi_clocks_ > 0 && --nmi_clocks_ == 0) {
      cpu_.set_nmi(false);
    }
    beat_ += psion3::kBeatHz;
    if (beat_ >= clock_hz_) {
      beat_ -= clock_hz_;
      beat();
    }
  }
  void beat() {
    chips_.beat();
    if (open_clocks_ > 0) {
      open_clocks_ -= clock_hz_ / psion3::kBeatHz;
      if (open_clocks_ <= 0) {
        open_clocks_ = 0;
        chips_.set_doors(false);
      }
    }
    if (tones_.sounding()) {
      tones_.tick();
    }
    lines_changed();
    sound_changed();
  }

  void lines_changed() {
    constexpr int kNmiClocks = 4;
    cpu_.set_intr(chips_.interrupt());
    if (chips_.take_nmi()) {
      nmi_clocks_ = kNmiClocks;
      cpu_.set_nmi(true);
    }
  }
  [[nodiscard]] std::uint16_t vector() const { return chips_.vector(); }

  void sound_changed() {
    constexpr int kFull = 32767 / 3;
    int wanted = 0;
    if constexpr (kOneChip) {
      wanted = (chips_.buzzer() ? kFull : 0) + codec_level();
    } else {
      constexpr int kQuiet = 4;
      wanted = chips_.buzzer() ? (chips_.loud() ? kFull : kFull / kQuiet) : 0;
      wanted += tones_.level() * (kFull / kQuiet) / devices::Pcd3311::kPeak;
    }
    wanted = wanted * volume_ / 100;
    if (wanted != sound_) {
      synth_.add_delta(sound_time(), wanted - sound_, wanted - sound_);
      sound_ = wanted;
    }
  }
  [[nodiscard]] int codec_level() const {
    if constexpr (kOneChip) {
      if (model_.board != Board::Three) {
        return 0;
      }
      const int level = from_a_law(chips_.sound()) / 2;
      if (model_.id == "3mx") {
        return level; // how its volume is set isn't known
      }
      constexpr int kAmplifier = 0x0008;
      constexpr int kConverter = 0x4000;
      constexpr int kSteps = 4;
      const int port = chips_.port_cd();
      const bool on = (port & kAmplifier) != 0 && (port & kConverter) != 0;
      return on ? level * (kSteps - ((port >> 6) & 3)) / kSteps : 0;
    }
    return 0;
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    return chips_.pages().read[address >> 16][address & 0xFFFF];
  }
  [[nodiscard]] std::uint16_t read(std::uint32_t address, bool word) const {
    const std::uint8_t* at = chips_.pages().read[(address & kAddressMask) >> 16] + (address & 0xFFFF);
    return static_cast<std::uint16_t>(at[0] | (word ? at[1] << 8 : 0));
  }
  void write(std::uint32_t address, std::uint16_t value, bool word) {
    address &= kAddressMask;
    if (chips_.guarded(address)) {
      chips_.refuse();
      lines_changed();
      return;
    }
    if (std::uint8_t* page = chips_.pages().write[address >> 16]) {
      page[address & 0xFFFF] = static_cast<std::uint8_t>(value);
      if (word) {
        page[(address & 0xFFFF) + 1] = static_cast<std::uint8_t>(value >> 8);
      }
    }
  }

  // ---- ports ----
  static constexpr std::uint16_t mask_of(std::uint32_t port, bool word) {
    return word ? std::uint16_t{0xFFFF} : (port & 1) != 0 ? std::uint16_t{0xFF00} : std::uint16_t{0x00FF};
  }
  [[nodiscard]] std::uint16_t in(std::uint32_t address, bool word) {
    const auto port = static_cast<std::uint16_t>(address);
    std::uint16_t value = 0;
    if (port < 0x100) {
      if (model_.board == Board::Laptop) {
        read_touchpad();
      }
      value = chips_.read(port, mask_of(port, word));
      cpu_.set_busy(chips_.busy());
      lines_changed();
    } else if (kOneChip && port < 0x120) {
      value = idle_serial_chip(port);
    }
    return (port & 1) != 0 ? static_cast<std::uint16_t>(value >> 8) : value;
  }
  void out(std::uint32_t address, std::uint16_t value, bool word) {
    const auto port = static_cast<std::uint16_t>(address);
    debug_.port_write(port, static_cast<std::uint8_t>(value));
    if (word) {
      debug_.port_write(static_cast<std::uint16_t>(port + 1), static_cast<std::uint8_t>(value >> 8));
    }
    if (port < 0x100) {
      const auto placed = (port & 1) != 0 ? static_cast<std::uint16_t>(value << 8) : value;
      if (model_.board == Board::Laptop) {
        read_touchpad();
      }
      chips_.write(port, placed, mask_of(port, word));
      cpu_.set_busy(chips_.busy());
      if (model_.board == Board::WorkaboutMx) {
        drive_eeprom();
      }
      lines_changed();
      sound_changed();
    } else if ((port & 0xFF00) == 0x200 && model_.board == Board::FirstThree) {
      tones_.write(static_cast<std::uint8_t>(value));
      sound_changed();
    }
  }

  // The touchpad is as large as the screen, and a converter tells where a finger is along one side at a time.
  void read_touchpad() {
    if constexpr (!kOneChip) {
      constexpr int kUp = 0x800;
      struct Range {
        int first;
        int last;
      };
      constexpr Range kAcross{0x0C0, 0x7C0};
      constexpr Range kDown{0x100, 0x640};
      const bool across = chips_.touch_across();
      const Range range = across ? kAcross : kDown;
      const int size = across ? model_.width : model_.height;
      const int at = std::clamp(across ? touch_at_[0] : touch_at_[1], 0, size - 1);
      const int value = range.first + (range.last - range.first) * at / (size - 1);
      power_.set_touch(static_cast<std::uint16_t>(value | (touched_ ? 0 : kUp)));
    }
  }

  void drive_eeprom() {
    if constexpr (kOneChip) {
      constexpr int kClock = 0x100;
      constexpr int kData = 0x200;
      constexpr int kSelect = 0x800;
      constexpr int kAnswerBit = 10;
      const int port = chips_.port_ab();
      eeprom_.set_lines((port & kSelect) != 0, (port & kClock) != 0, (port & kData) != 0);
      chips_.set_ports(static_cast<std::uint16_t>(eeprom_.output() ? 1 << kAnswerBit : 0), 0);
    }
  }

  // ---- the picture ----
  struct Colours {
    std::uint32_t paper;
    std::uint32_t grey;
    std::uint32_t ink;
  };
  [[nodiscard]] Colours colours() const {
    switch (model_.board) {
    case Board::Laptop:
    case Board::Handheld:
      return {0xFF83888B, 0xFF70727A, 0xFF1E1C2A};
    case Board::FirstThree:
      return {0xFFAAB4A0, 0xFF7D8069, 0xFF2A2A20};
    default:
      return {0xFFBEDCBE, 0xFF7C8E72, 0xFF26301F};
    }
  }

  void draw() {
    const Colours shade = colours();
    if (!chips_.display_on()) {
      std::fill(pixels_.begin(), pixels_.end(), shade.paper);
      return;
    }
    const int panels = model_.two_panels() ? 2 : 1;
    const int height = model_.height / panels;
    std::uint32_t* out = pixels_.data();
    for (int panel = 0; panel < panels; ++panel) {
      for (int y = 0; y < height; ++y) {
        for (int column = 0; column < model_.width / 8; ++column) {
          const auto [black, grey] = display_bytes(panel, y * chips_.line_bytes() + column);
          for (int bit = 0; bit < 8; ++bit) {
            *out++ = ((black >> bit) & 1) != 0 ? shade.ink : ((grey >> bit) & 1) != 0 ? shade.grey : shade.paper;
          }
        }
      }
    }
  }
  [[nodiscard]] std::pair<std::uint8_t, std::uint8_t> display_bytes(int panel, int at) const {
    if constexpr (kOneChip) {
      return {chips_.display_byte(static_cast<std::size_t>(at)),
              chips_.display_byte(static_cast<std::size_t>(at + chips_.plane_bytes()))};
    } else {
      constexpr std::size_t kInMemory = 0x0400;
      constexpr std::size_t kInItsOwn = 0x8000;
      constexpr int kSecondPanel = 0x4000;
      const auto& own = chips_.display_memory();
      const auto offset = static_cast<std::size_t>(panel * kSecondPanel + at);
      return {own.empty() ? ram_[kInMemory + offset] : own[(kInItsOwn + offset) % own.size()], std::uint8_t{0}};
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {model_.keyboard_style}; }

  // The battery keeps the whole machine, off or on: it comes back as it was left.
  [[nodiscard]] std::string save_ram_name() const override { return save_name_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::byte> kept;
    auto archive = StateArchive::writer(kept);
    const_cast<Psion3*>(this)->sync_machine(archive); // a writer only reads
    std::vector<std::uint8_t> bytes(kept.size());
    std::transform(kept.begin(), kept.end(), bytes.begin(),
                   [](std::byte value) { return std::to_integer<std::uint8_t>(value); });
    return bytes;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    try {
      auto archive = StateArchive::reader(std::as_bytes(data));
      sync_machine(archive);
      find_disks();
    } catch (const StateError&) {
      power_on();
    }
  }

  // Everything but the frame's own and the disks that came as files.
  void sync_machine(StateArchive& archive) {
    archive.section("psion3", 1, [&] {
      const std::size_t size = ram_.size();
      archive.sync_vector("ram", ram_);
      if (ram_.size() != size) {
        ram_.resize(size);
        throw StateError("state: the Psion has another amount of memory");
      }
      archive.sync("second_acknowledge", link_.second_acknowledge_);
      archive.sync("beat", beat_);
      archive.sync("nmi_clocks", nmi_clocks_);
      archive.sync("halted_clocks", halted_clocks_);
      archive.sync("open_clocks", open_clocks_);
      archive.sync("on_held", on_held_);
      archive.sync("sound", sound_);
      cpu_.sync_state(archive);
      chips_.sync_state(archive);
      power_.sync_state(archive);
      tones_.sync_state(archive);
      eeprom_.sync_state(archive);
      for (std::size_t drive = 0; drive < slots_.size(); ++drive) {
        drives_[drive].sync_state(archive);
        if (fitted_[drive]) {
          fitted_[drive]->sync_state(archive);
        }
      }
    });
  }

  const psion3::Model& model_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  psion3::SerialBus bus_;
  psion3::Keyboard keyboard_;
  Chips chips_;
  Link<Psion3> link_;
  Cpu cpu_;
  psion3::PowerSupply power_;
  devices::Pcd3311 tones_{psion3::kBeatHz};
  devices::Nmc93c46 eeprom_;

  std::array<psion3::DiskDrive, kMostDrives> drives_;
  std::vector<std::unique_ptr<psion3::DiskSlot>> slots_;
  SlotBay bay_;
  std::array<std::optional<DiskImage>, kMostDrives> fitted_; // the machine's own, and those that the settings chose
  std::string save_name_;

  int beat_ = 0;
  int nmi_clocks_ = 0; // that the line stays up
  int halted_clocks_ = 0;
  int open_clocks_ = 0; // until the disks' door is shut again
  bool on_held_ = false;
  int volume_ = 50;
  int sound_ = 0; // the level now

  std::size_t touch_ = 0;
  std::size_t touch_x_ = 0;
  std::size_t touch_y_ = 0;
  bool touched_ = false;
  std::array<int, 2> touch_at_{};

  std::vector<std::uint32_t> pixels_;
  X86Debug<Cpu> debug_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

class Psion3Factory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"psion3",
                                "",
                                "Series 3",
                                "Psion Series 3",
                                "Nigel Barnes, Vitrine contributors",
                                "Psion's 16-bit computers: the Series 3 family, Acorn's Pocket Books, the Siena, the "
                                "rugged Workabout and HC models, and the earlier MC laptops. They run EPOC, can be "
                                "programmed in OPL, and keep their files when switched off. Press ESC to turn them on.",
                                "Psion",
                                1989};
    return kInfo;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Psion ");
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "NEC V30H, 7.68 MHz, in ASIC9", "LCD, 480 x 160, black and grey", "digital sound and a buzzer", "2 MB",
         "Solid State Disks, two drives"},
        {"3a", "", "", "", "512K", ""},
        {"3|3s|pocketbook", "NEC V30, 3.84 MHz", "LCD, 240 x 80", "PCD3311 tones and a buzzer", "256K", ""},
        {"3mx", "NEC V30MX, 27.6 MHz, in ASIC9MX", "", "", "", ""},
        {"pocketbook2", "", "", "", "1 MB", ""},
        {"siena", "", "LCD, 240 x 160, black and grey", "buzzer", "512K", "Solid State Disks, one drive in a box"},
        {"workabout", "", "LCD, 240 x 100, black and grey", "buzzer", "1 MB", ""},
        {"workaboutmx", "NEC V30MX, 27.6 MHz, in ASIC9MX", "LCD, 240 x 100, black and grey", "buzzer", "", ""},
        {"hc100|hc110|hc120", "NEC V30, 3.84 MHz", "LCD, 160 x 80", "buzzer", "128K", ""},
        {"hc110", "", "", "", "256K", ""},
        {"hc120", "", "", "", "512K", ""},
        {"mc200|mc400|mcword", "Intel 80C86, 7.68 MHz", "LCD, 640 x 400", "buzzer", "256K",
         "Solid State Disks, four drives"},
        {"mc200", "", "LCD, 640 x 200", "", "128K", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const auto& model : psion3::models()) {
        models.push_back({std::string(model.id), std::string(model.label)});
      }
      schema.add_enum("model", "Model", "The machine.", "3a2", std::move(models));
      std::vector<SettingOption> versions;
      for (const auto& rom : psion3::roms()) {
        versions.push_back({std::string(rom.version), rom.label});
      }
      schema.add_enum("rom", "System ROM", "The version, and the languages it speaks.", "3.40", std::move(versions));
      std::vector<std::string> with_second;
      for (const auto& rom : psion3::roms()) {
        std::vector<std::string> made_for;
        for (const auto& model : psion3::models()) {
          if (rom.made_for(model.id)) {
            made_for.emplace_back(model.id);
          }
        }
        schema.option_models("rom", std::string(rom.version), made_for);
      }
      for (const auto& model : psion3::models()) {
        if (model.drives > 1) {
          with_second.emplace_back(model.id);
        }
      }
      schema.group("Solid State Disks");
      const std::vector<SettingOption> disks = {{"none", "Empty"},
                                                {"ram128", "New RAM disk, 128K"},
                                                {"ram512", "New RAM disk, 512K"},
                                                {"ram1024", "New RAM disk, 1 MB"}};
      schema.add_enum("disk_a", "Drive A:",
                      "A disk inserted from a file takes the place of the one chosen here. The machine formats a new "
                      "one from its own Disk menu.",
                      "none", disks);
      schema.add_enum("disk_b", "Drive B:", "The other side's.", "none", disks);
      schema.for_models(with_second);
      return schema;
    }();
    return kSync;
  }

  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"rom"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    for (const auto& known : psion3::models()) {
      if (known.id == model) {
        return {{"rom", std::string(known.default_rom)}};
      }
    }
    return {};
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The loudspeaker and the buzzer.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const auto& rom : psion3::roms()) {
        const auto& model = psion3::find_model(rom.models.substr(0, rom.models.find(',')));
        std::string name = std::string(model.short_name) + ": " + rom.label;
        name[std::string(model.short_name).size() + 2] = 'v';
        for (std::size_t part = 0; part < rom.chips.size(); ++part) {
          const auto& chip = rom.chips[part];
          std::string label = name;
          if (rom.interleaved) {
            label += part == 0 ? ", low bytes" : ", high bytes";
          } else if (rom.chips.size() > 1) {
            label += ", chip " + std::to_string(part + 1);
          }
          list.push_back({chip.firmware, label, false, {{chip.sha1, chip.size, label}}});
        }
      }
      constexpr const char* kDisks[] = {"Pocket Book: spelling checker, on a disk", "MC 200: system disk",
                                        "MC 400: system disk", "MC Word: system disk"};
      std::size_t which = 0;
      for (const auto& disk : psion3::fitted_disks()) {
        const char* label = kDisks[which++];
        list.push_back({disk.firmware, label, false, {{disk.sha1, disk.size, label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = psion3::Keyboard::bindings();
    bindings["Touch"] = "Mouse Left";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    const auto& model = psion3::find_model(params.sync_settings.get_string("model"));
    if (model.one_chip()) {
      return std::make_unique<Psion3<V30, psion3::Asic9>>(params, model);
    }
    if (model.board == Board::Laptop) {
      return std::make_unique<Psion3<I8086, psion3::Asic12>>(params, model);
    }
    return std::make_unique<Psion3<V30, psion3::Asic12>>(params, model);
  }
};

} // namespace

const emu::CoreFactory& psion3_factory() {
  static const Psion3Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
