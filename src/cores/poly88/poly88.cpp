// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/poly88/poly88.cpp, poly88_m.cpp (BSD-3-Clause, Miodrag Milanovic) and
// src/devices/bus/s100/polyvti.cpp (BSD-3-Clause, Miodrag Milanovic, AJR), for the memory map, the ports, the
// interrupts' vectors and how the video board draws its characters and blocks
// Modifications: written anew as a machine of Vitrine's

// PolyMorphic Systems' Poly-88 (1976): an 8080A at 1.8432 MHz in a small S-100 box, with the company's Video Terminal
// Interface board for the picture and the keyboard, a monitor of 1K and, here, Tiny BASIC in the two ROM sockets beside
// it.
//
// The processor board:
//   0000-03FF  the monitor
//   0400-0BFF  two more ROMs (Tiny BASIC)
//   0C00-0FFF  512 bytes of RAM, twice
//   ports 00/01 (and 02/03)  the 8251 of the cassette interface
//   ports 04-07  written: the baud rate; bit 5 takes the board's ROM and RAM out of the map
//   ports 08-0B  written: the interrupt is put out
// On the bus:
//   2000 upwards  RAM cards of 16K
//   F800-FBFF  the video board's memory: 16 lines of 64
//   ports F8, F9  the keyboard's code, and bit 0 low while one waits
//
// The Poly-8813 (1977) is the same boards in a larger case with up to three disk drives:
//   0400-0BFF  the two ROMs of the disk system
//   1800-1BFF, ports 18, 19  the video board and its keyboard
//   ports 08-0F  read: the board's ROM and RAM in (08) or out (0C) of the map, for CP/M
//   ports 20, 21, 28-2B  the disk controller (devices/storage/floppy/controllers/poly_mini), which gives RST 2
//
// A character's bit 7 chooses a letter of the MCM6571 (7 by 9 dots in a cell of 10 by 15); without it the low six bits
// are six blocks, two across and three down, dark where the bit is set.
//
// The interrupts are restarts: the mains' 60 Hz gives RST 6, the keyboard RST 5, the 8251 RST 4 and the disk RST 2;
// a write to ports 0C-0F gives RST 7 after one instruction of the program that the monitor steps through.
//
// See docs/poly88.md.

#include "cores/poly88/poly88.h"

#include "cores/shared/ascii_keyboard.h"
#include "cores/shared/automatic_tape.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/sector_disk_slot.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/storage/floppy/controllers/poly_mini/poly_mini.h"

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
#include <vector>

namespace vitrine::cores {

class Poly88;

namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 1'843'200; // 16.5888 MHz through the 8224
constexpr int kFramesASecond = 60;
constexpr int kFrameCycles = kClockHz / kFramesASecond;

constexpr std::size_t kRomSize = 0x400;
constexpr std::size_t kBoardRoms = 3;
constexpr std::uint16_t kBoardSpace = 0x1000;
constexpr std::uint16_t kBoardRam = 0x0C00;
constexpr std::size_t kBoardRamSize = 0x200;
constexpr std::uint16_t kCards = 0x2000;
constexpr std::uint16_t kVideo = 0xF800, kDiskMachineVideo = 0x1800; // the high byte is its first port too
constexpr std::size_t kVideoSize = 0x400;
constexpr std::size_t kFontSize = 0x800;

constexpr std::uint8_t kBoardOff = 0x20; // of the baud rate's port
constexpr std::uint8_t kRestart2 = 0xD7, kRestart4 = 0xE7, kRestart5 = 0xEF, kRestart6 = 0xF7, kRestart7 = 0xFF;
constexpr std::uint8_t kSendReady = 0x01, kReceived = 0x02, kSendEmpty = 0x04, kSyncFound = 0x40;
// The 8251's command, and its mode's bits.
constexpr std::uint8_t kSendOn = 0x01, kReceiveOn = 0x04, kChipReset = 0x40, kHunt = 0x80;
constexpr std::uint8_t kSynchronous = 0x03; // none of these two bits: synchronous
constexpr std::uint8_t kOneSync = 0x80;
// A character's time on a tape: eleven bits at 300 baud in byte mode, eight at 2400 in Polyphase.
constexpr int kByteClocks = kClockHz * 11 / 300;
constexpr int kPolyphaseClocks = kClockHz * 8 / 2400;

constexpr int kColumns = 64;
constexpr int kRows = 16;
constexpr int kCellWidth = 10;
constexpr int kCellHeight = 15;
constexpr int kWidth = kColumns * kCellWidth;
constexpr int kHeight = kRows * kCellHeight;
constexpr std::uint32_t kDark = 0xFF101410u;
constexpr std::uint32_t kLit = 0xFFE8F0E8u;

constexpr int kStepAfter = 2; // instructions from the single step's port to its interrupt

constexpr int kAsciiLine = 0;
constexpr const char* kDiskModel = "Poly-8813";

// The MCM6571's letters whose tails hang: it draws these three lines lower.
constexpr std::array<std::uint8_t, 128> kLowered = {
    0, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0};

struct Link {
  Poly88* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t address, bool interrupt);
};

std::vector<std::uint8_t> rom_of(const CoreCreateParams& params, const char* id, std::size_t size, bool needed) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    if (needed) {
      throw std::runtime_error(std::string("The Poly-88 needs its ROMs (") + id + "): see the firmware manager.");
    }
    return std::vector<std::uint8_t>(size, 0xFF);
  }
  return {data->begin(), data->end()};
}

} // namespace

class Poly88 final : public MachineBase, private OnScreenKeyboard, private DriveActivity, private DiskInfo {
  using Cpu = devices::I8080<Link>;
  friend Link;

public:
  explicit Poly88(const CoreCreateParams& params)
      : MachineBase("Poly-88", kClockHz, kFrameCycles),
        disk_machine_(params.sync_settings.get_string("model") == kDiskModel),
        video_at_(disk_machine_ ? kDiskMachineVideo : kVideo),
        font_(rom_of(params, "poly88.characters", kFontSize, true)), link_{this}, cpu_(link_),
        keyboard_(controller_, AsciiKeyboard::rows(kAsciiLine)), ascii_(keyboard_, kAsciiLine),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    using Ids = std::array<const char*, kBoardRoms>;
    const Ids ids = disk_machine_ ? Ids{"poly88.monitor", "poly88.disk1", "poly88.disk2"}
                                  : Ids{"poly88.monitor", "poly88.rom2", "poly88.rom3"};
    for (std::size_t rom = 0; rom < kBoardRoms; ++rom) {
      const auto data = rom_of(params, ids[rom], kRomSize, rom == 0 || disk_machine_);
      std::ranges::copy(data, roms_.begin() + static_cast<std::ptrdiff_t>(rom * kRomSize));
    }
    ram_.resize(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * 1024);
    add_power_buttons();
    if (disk_machine_) {
      for (SectorDiskSlot& slot : disk_slots_) {
        bay_.attach(slot);
      }
      offer<DriveActivity>(*this);
      offer<DiskInfo>(*this);
    }
    bay_.attach(tape_slot_);

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(board_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(deck_);
    offer_debugger(debug_);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    ascii_.sample();
    if (ascii_.ready() && !key_waits_) {
      key_ = ascii_.read();
      key_ = key_ == 0x08 ? 0x7F : key_; // the monitor's rubout
      key_waits_ = true;
      interrupt(kRestart5);
    }
    interrupt(kRestart6); // the mains
    while (frame_cycle_ < kFrameCycles) {
      advance_clock(reset_held_ ? 1 : static_cast<int>(cpu_.step()));
      if (clock_ >= next_character_) {
        turn_tape();
      }
      if (disk_machine_ && clock_ >= disks_.next_hole()) {
        disks_.pass_hole();
        offer_disk_interrupt();
      }
    }
    if (flags.render_video) {
      draw();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kWidth, 480, 1};
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("poly88", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("board_ram", std::span(board_ram_));
      archive.sync_array("video", std::span(video_));
      cpu_.sync_state(archive);
      ascii_.sync_state(archive);
      archive.sync("board_off", board_off_);
      archive.sync("waiting", waiting_);
      archive.sync("vector", vector_);
      archive.sync("key", key_);
      archive.sync("key_waits", key_waits_);
      tape_slot_.sync_state(archive);
      archive.sync("tape_at", tape_at_);
      archive.sync("next_character", next_character_);
      archive.sync("mode_wanted", mode_wanted_);
      archive.sync("syncs_wanted", syncs_wanted_);
      archive.sync("mode", mode_);
      archive.sync("command", command_);
      archive.sync_array("sync", std::span(sync_));
      archive.sync("hunting", hunting_);
      archive.sync("matched", matched_);
      archive.sync("received", received_);
      archive.sync("have_received", have_received_);
      archive.sync("sync_found", sync_found_);
      archive.sync("send_full", send_full_);
      if (archive.section_version() >= 2) {
        archive.sync("step_in", step_in_);
      }
    });
    if (disk_machine_) {
      for (SectorDiskSlot& slot : disk_slots_) {
        slot.sync_state(archive);
      }
      disks_.sync_state(archive);
    }
  }

private:
  [[nodiscard]] SectorDiskSlot disk_slot(std::size_t drive, const char* id, const char* name) {
    return SectorDiskSlot({id, name, {"pm", "pms"}}, disks_.drive(drive).disk, devices::read_pm, devices::write_pm);
  }

  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    board_ram_.fill(0);
    video_.fill(0xA0); // spaces
    ascii_.reset();
    reset_line();
  }
  void reset_line() override {
    board_off_ = false;
    waiting_ = 0;
    key_waits_ = false;
    step_in_ = 0;
    mode_wanted_ = true;
    syncs_wanted_ = 0;
    command_ = 0;
    hunting_ = false;
    have_received_ = false;
    sync_found_ = false;
    send_full_ = false;
    disks_.reset(clock_);
    cpu_.set_interrupt(false);
    cpu_.reset();
  }

  // The interrupts wait their turn, the lowest restart first; each stays until it is taken.
  void interrupt(std::uint8_t restart) {
    waiting_ |= static_cast<std::uint8_t>(1u << (restart >> 3 & 7));
    offer_interrupt();
  }
  void offer_interrupt() {
    for (unsigned restart = 0; restart < 8; ++restart) {
      if ((waiting_ >> restart & 1) != 0) {
        vector_ = static_cast<std::uint8_t>(0xC7 | restart << 3);
        cpu_.set_interrupt(true, vector_);
        return;
      }
    }
    cpu_.set_interrupt(false);
  }
  void end_interrupt() {
    waiting_ &= static_cast<std::uint8_t>(~(1u << (vector_ >> 3 & 7)));
    offer_interrupt();
  }

  // The disk controller's stays only as long as it asks.
  void offer_disk_interrupt() {
    if (disks_.interrupt()) {
      interrupt(kRestart2);
    } else {
      waiting_ &= static_cast<std::uint8_t>(~(1u << (kRestart2 >> 3 & 7)));
      offer_interrupt();
    }
  }

  // ---- memory ----
  [[nodiscard]] bool on_video(std::uint16_t address) const {
    return address >= video_at_ && address < video_at_ + kVideoSize;
  }
  [[nodiscard]] bool on_board(std::uint16_t address) const { return !board_off_ && address < kBoardSpace; }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (on_board(address)) {
      return address >= kBoardRam ? board_ram_[address % kBoardRamSize] : roms_[address];
    }
    if (on_video(address)) {
      return video_[address - video_at_];
    }
    return address >= kCards && address - kCards < static_cast<int>(ram_.size()) ? ram_[address - kCards]
                                                                                 : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (on_board(address)) {
      if (address >= kBoardRam) {
        board_ram_[address % kBoardRamSize] = value;
      }
    } else if (on_video(address)) {
      video_[address - video_at_] = value;
    } else if (address >= kCards && address - kCards < static_cast<int>(ram_.size())) {
      ram_[address - kCards] = value;
    }
  }

  // ---- the ports ----
  // ---- the cassette's 8251 ----
  // A tape here is its characters, as the 8251 would have had them from the interface (.cas): it turns while the
  // receiver is on, and gives one in each character's time. Nothing is sent: a save goes nowhere.
  [[nodiscard]] bool synchronous() const { return (mode_ & kSynchronous) == 0; }
  void turn_tape() {
    next_character_ = clock_ + (synchronous() ? kPolyphaseClocks : kByteClocks);
    // What was written to send has gone in a character's time, if sending is on: nothing records it. A program that
    // wants no interrupts for sending leaves a character there with sending off, and the status says "not ready".
    if (send_full_ && (command_ & kSendOn) != 0 && !mode_wanted_) {
      send_full_ = false;
      interrupt(kRestart4);
    }
    if (mode_wanted_ || (command_ & kReceiveOn) == 0 || tape_at_ >= tape_.size()) {
      return;
    }
    if (have_received_) { // the tape waits for a character that wasn't taken: a real one would have lost it
      constexpr int kWait = 256;
      next_character_ = clock_ + kWait;
      interrupt(kRestart4);
      return;
    }
    const std::uint8_t character = tape_[tape_at_++];
    if (synchronous() && hunting_) { // nothing is taken until the sync characters have gone by
      const std::size_t wanted = (mode_ & kOneSync) != 0 ? 1 : 2;
      matched_ = character == sync_[matched_] ? matched_ + 1 : character == sync_[0] ? 1 : 0;
      if (matched_ == wanted) {
        hunting_ = false;
        sync_found_ = true;
      }
      return;
    }
    received_ = character;
    have_received_ = true;
    interrupt(kRestart4);
  }
  [[nodiscard]] std::uint8_t read_usart(bool status) {
    if (!status) {
      have_received_ = false;
      return received_;
    }
    const auto value = static_cast<std::uint8_t>((send_full_ ? 0 : kSendReady | kSendEmpty) |
                                                 (have_received_ ? kReceived : 0) | (sync_found_ ? kSyncFound : 0));
    sync_found_ = false;
    return value;
  }
  void write_usart(bool control, std::uint8_t value) {
    if (!control) {
      send_full_ = !mode_wanted_;
      return;
    }
    if (mode_wanted_) {
      mode_ = value;
      mode_wanted_ = false;
      syncs_wanted_ = (value & kSynchronous) != 0 ? 0 : (value & kOneSync) != 0 ? 1 : 2;
      sync_ = {};
    } else if (syncs_wanted_ > 0) {
      sync_[(mode_ & kOneSync) != 0 ? 0 : 2 - static_cast<std::size_t>(syncs_wanted_)] = value;
      --syncs_wanted_;
    } else if ((value & kChipReset) != 0) {
      mode_wanted_ = true;
      command_ = 0;
      have_received_ = false;
      sync_found_ = false;
      send_full_ = false;
    } else {
      if ((value & kReceiveOn) != 0 && (command_ & kReceiveOn) == 0) {
        next_character_ = clock_ + (synchronous() ? kPolyphaseClocks : kByteClocks);
      }
      if ((value & kSendOn) != 0 && (command_ & kSendOn) == 0 && !send_full_) {
        interrupt(kRestart4); // ready to send
      }
      command_ = value;
      if ((value & kHunt) != 0) {
        hunting_ = true;
        matched_ = 0;
      }
    }
  }
  void set_tape(std::span<const std::uint8_t> image) {
    tape_.assign(image.begin(), image.end());
    tape_at_ = 0;
  }

  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    if (port < 0x04) {
      return read_usart((port & 1) != 0);
    }
    if ((port & 0xFC) == video_at_ >> 8) {
      polled_ = true;
      if ((port & 1) != 0) {
        return static_cast<std::uint8_t>(0x7E | (key_waits_ ? 0 : 1));
      }
      key_waits_ = false;
      return key_;
    }
    if (disk_machine_) {
      switch (port & 0xFC) {
      case 0x08:
      case 0x0C: // reading it is enough
        board_off_ = (port & 0xFC) == 0x0C;
        break;
      case 0x20:
        return disks_.read_serial((port & 1) != 0, clock_);
      case 0x28: {
        const std::uint8_t value = disks_.read_port(port & 3);
        offer_disk_interrupt();
        return value;
      }
      default:
        break;
      }
    }
    return 0xFF;
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port & 0xFC) {
    case 0x00:
      write_usart((port & 1) != 0, value);
      break;
    case 0x04:
      board_off_ = (value & kBoardOff) != 0;
      break;
    case 0x08: // the board's own way of putting the interrupt out; here it went when it was taken
      break;
    case 0x0C: // the single step: an interrupt after the return and one instruction of the program
      step_in_ = kStepAfter;
      break;
    case 0x20:
      if (disk_machine_) {
        disks_.write_serial((port & 1) != 0, value, clock_);
      }
      break;
    case 0x28:
      if (disk_machine_) {
        disks_.write_port(port & 3, value);
        offer_disk_interrupt();
      }
      break;
    default:
      break;
    }
  }

  // ---- the picture ----
  void draw() {
    for (int row = 0; row < kRows; ++row) {
      for (int column = 0; column < kColumns; ++column) {
        const std::uint8_t code = video_[static_cast<std::size_t>(row * kColumns + column)];
        for (int line = 0; line < kCellHeight; ++line) {
          std::uint32_t* out = &framebuffer_[static_cast<std::size_t>(row * kCellHeight + line) * kWidth +
                                             static_cast<std::size_t>(column * kCellWidth)];
          if ((code & 0x80) == 0) { // six blocks, dark where the bit is set
            for (int dot = 0; dot < kCellWidth; ++dot) {
              const int block = 5 - (dot / 5 * 3 + line / 5);
              out[dot] = (code >> block & 1) != 0 ? kDark : kLit;
            }
            continue;
          }
          const int letter = code & 0x7F;
          const int first = kLowered[static_cast<std::size_t>(letter)] != 0 ? 3 : 0;
          const int dots =
              line >= first && line < first + 9 ? font_[static_cast<std::size_t>(letter * 16 + line - first)] : 0;
          for (int dot = 0; dot < kCellWidth; ++dot) {
            out[dot] = dot < 7 && (dots >> (6 - dot) & 1) != 0 ? kLit : kDark;
          }
        }
      }
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  // the 380Z's look serves: black keys in a black case
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"rm380z"}; }

  // ---- emu::DriveActivity and emu::DiskInfo ----
  [[nodiscard]] std::vector<Drive> drives() const override {
    constexpr int kStepMilliseconds = 40; // a Shugart SA-400's
    std::vector<Drive> list;
    for (std::size_t index = 0; index < disk_slots_.size(); ++index) {
      Drive shown;
      shown.kind = "5.25inch";
      shown.disk = disk_slots_[index].disk() != nullptr;
      shown.motor = shown.disk && disks_.motors_on();
      shown.steps = disks_.drive(index).steps;
      shown.step_ms = kStepMilliseconds;
      list.push_back(shown);
    }
    return list;
  }
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(disk_slots_.size()); }
  [[nodiscard]] Live disk_live(int drive) const override {
    const auto index = static_cast<std::size_t>(drive);
    return {disks_.drive(index).cylinder, disk_slots_[index].disk() != nullptr && disks_.motors_on()};
  }
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override {
    return disk_slots_[static_cast<std::size_t>(drive)].report("10 hard sectors of 256 bytes", 0,
                                                               devices::PolyMiniDisk::kDataBytes);
  }
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return disk_slots_[static_cast<std::size_t>(drive)].slot().id;
  }

  const bool disk_machine_; // the Poly-8813
  const std::uint16_t video_at_;
  std::vector<std::uint8_t> font_;
  std::array<std::uint8_t, kBoardRoms * kRomSize> roms_{};
  std::array<std::uint8_t, kBoardRamSize> board_ram_{};
  std::array<std::uint8_t, kVideoSize> video_{};
  std::vector<std::uint8_t> ram_;
  Link link_;
  Cpu cpu_;
  MatrixKeyboard keyboard_;
  AsciiKeyboard ascii_;
  devices::PolyMiniDisk disks_{kClockHz};
  std::array<SectorDiskSlot, devices::PolyMiniDisk::kDrives> disk_slots_{disk_slot(0, "disk1", "Disk drive 1"),
                                                                         disk_slot(1, "disk2", "Disk drive 2"),
                                                                         disk_slot(2, "disk3", "Disk drive 3")};
  SlotBay bay_;
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * kHeight, kDark);

  bool board_off_ = false;
  std::uint8_t waiting_ = 0; // a bit for each restart that is asked for
  std::uint8_t vector_ = kRestart6;
  int step_in_ = 0; // instructions left before the single step's interrupt
  std::uint8_t key_ = 0;
  bool key_waits_ = false;

  std::vector<std::uint8_t> tape_;
  std::size_t tape_at_ = 0;
  std::int64_t next_character_ = 0;
  bool mode_wanted_ = true; // the 8251 takes its mode first, then its sync characters, then commands
  int syncs_wanted_ = 0;
  std::uint8_t mode_ = 0;
  std::uint8_t command_ = 0;
  std::array<std::uint8_t, 2> sync_{};
  bool hunting_ = false;
  std::size_t matched_ = 0;
  std::uint8_t received_ = 0;
  bool have_received_ = false;
  bool sync_found_ = false;
  bool send_full_ = false;
  ImageSlot tape_slot_{{"tape", "Cassette", {"cas"}, false},
                       [](std::span<const std::uint8_t> image, const std::string&) {
                         if (image.empty()) {
                           throw std::runtime_error("The tape is empty.");
                         }
                       },
                       [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                         if (!restored) {
                           set_tape(image);
                         } else {
                           tape_.assign(image.begin(), image.end());
                         }
                       }};

  AutomaticTape deck_{0, [this] {
                        const double character =
                            static_cast<double>(synchronous() ? kPolyphaseClocks : kByteClocks) / kClockHz;
                        const bool in = !tape_.empty();
                        const bool turning = in && !mode_wanted_ && (command_ & kReceiveOn) != 0;
                        return AutomaticTape::Now{in, turning && tape_at_ < tape_.size(), false,
                                                  static_cast<double>(tape_at_) * character,
                                                  static_cast<double>(tape_.size()) * character};
                      }};

  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span(video_)};
  ByteSpanDomain board_domain_{"Board RAM", std::span(board_ram_)};
};

namespace {

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) { machine_->write_port(port, value); }
void Link::instruction_start(std::uint16_t address, bool interrupt) {
  if (interrupt) {
    machine_->end_interrupt();
  } else if (machine_->step_in_ > 0 && --machine_->step_in_ == 0) {
    machine_->interrupt(kRestart7); // it is taken when this one has ended
  }
  machine_->debug_.instruction(address, interrupt);
}

class Poly88Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"poly88",
                                "",
                                "Poly-88",
                                "Poly-88",
                                "Miodrag Milanovic, AJR, Vitrine contributors",
                                "PolyMorphic's S-100 computers: the small Poly-88 with a monitor and Tiny BASIC in "
                                "ROM, and the Poly-8813 with its own disk system.",
                                "PolyMorphic Systems",
                                1976};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Intel 8080A, 1.84 MHz", "Video Terminal Interface: 64x16 characters or 128x48 blocks", "none",
         "512 bytes on the board, 16K to 48K on cards", "cassette (byte and Polyphase), ROM"},
        {kDiskModel, "", "", "", "512 bytes on the board, 16K to 56K on cards",
         "three 5.25-inch disk drives (hard sectors), cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The Poly-88, which works from its ROMs and tapes, or the Poly-8813 with three disk drives.",
                      "Poly-88", {{"Poly-88", "Poly-88"}, {kDiskModel, "Poly-8813"}});
      schema.add_enum("ram", "Memory",
                      "RAM cards, from 2000 up. The Poly-8813's system and its BASIC want 32K or more; the Poly-88's "
                      "video board covers a kilobyte of 56K.",
                      "16", {{"16", "16K"}, {"32", "32K"}, {"48", "48K"}, {"56", "56K"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"poly88.monitor",
         "Monitor",
         true,
         {{"c6cf4b89bdde200813d34aab08150d5f3025ce33", kRomSize, "Poly-88 monitor 4.0"}}},
        {"poly88.rom2",
         "Tiny BASIC, first ROM",
         false,
         {{"bc606c58ef5f046200bdf402eda66ec070464306", kRomSize, "Tiny BASIC 1"}}},
        {"poly88.rom3",
         "Tiny BASIC, second ROM",
         false,
         {{"eb6fb0356d2fb153111cfddf39eab10253cb4c53", kRomSize, "Tiny BASIC 2"}}},
        {"poly88.disk1",
         "Poly-8813 disk system, first ROM",
         false,
         {{"228eb54b9f62649b3b674e9f1bf21f2981e12c03", kRomSize, "Poly-8813 disk system, 0400"}}},
        {"poly88.disk2",
         "Poly-8813 disk system, second ROM",
         false,
         {{"767f2111b4eb856a077b1b4afe9209aca3866e52", kRomSize, "Poly-8813 disk system, 0800"}}},
        {"poly88.characters",
         "Characters (MCM6571)",
         true,
         {{"7b9fee0c8ef2605b85d12b6d9fe8feb82418c63a", kFontSize, "MCM6571"}}},
    };
    return kFirmware;
  }

  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"ram", std::string(model == kDiskModel ? "56" : "16")}};
  }
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(AsciiKeyboard::rows(kAsciiLine));
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Poly88>(params);
  }
};

} // namespace

const emu::CoreFactory& poly88_factory() {
  static const Poly88Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
