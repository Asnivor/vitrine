// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/drives/hp_amigo/hpib_lines.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// A disk unit on the HP-IB that speaks HP's "Amigo" command set, as the Series 80's Mass Storage ROM and the HP 150
// drive it: an HP 82901M, two 5.25-inch drives of 270K (33 cylinders, 2 heads, 16 sectors of 256 bytes) behind one
// HP-IB address, or another unit by its Model.
// It is a model of the unit at the level of the cable: the handshake of the three wires, the addressing, the
// parallel poll, and the commands' answers. Nothing of the unit's own electronics or program is here, and nothing of
// the disk's surface: a disk is its sectors in order (a LIF volume, or whatever the machine wrote).
//
// What it answers (written from the Amigo command set as HP's 9895A and 82901 manuals describe it, and from what
// the HP-85's and HP-86B's ROMs send; see the README for what was seen to work):
//
//   Identify (UNT, then this address as a secondary)   the model's two bytes: 01 04
//   Listen, secondary 08, 0A, 0B or 0C: a command, its opcode first
//     02 unit cyl cyl head sector   Seek              0C 0 cyl cyl head sector   Set address record
//     03 unit                       Request status (then talk 08: four bytes)
//     14 0                          Request logical address (then talk 08: cylinder, head, sector)
//     05 unit                       Read (then talk 00: sectors of 256 bytes, the address counting on)
//     08 unit                       Write (then listen 00: sectors of 256 bytes); secondary 09 the same
//     0B unit                       Initialise: as Write
//     07 unit count count           Verify: the address counts on, and stops one cylinder past the disk's end
//     18 unit type interleave fill  Format: every byte of the disk is `fill`
//     15                            End: no more parallel poll answers
//   Listen, secondary 10: one byte, "Amigo clear"; the Device Clear commands do the same
//   Talk, secondary 10: DSJ, one byte: 0 all well, 1 the last command failed (ask for the status), 2 after power-on
//
// After each command, and after each transfer of data, the unit answers a parallel poll on the line of its address
// (address 0 on DIO8), which is how the controller knows that it may go on.
class AmigoDrive {
public:
  static constexpr int kUnits = 2;
  static constexpr int kCylinders = 33;
  static constexpr int kHeads = 2;
  static constexpr int kSectors = 16;
  static constexpr std::size_t kSectorBytes = 256;
  static constexpr std::size_t kDiskBytes = static_cast<std::size_t>(kCylinders) * kHeads * kSectors * kSectorBytes;

  // What the unit is. One with a single drive answers for any other as for a drive with no disk.
  struct Model {
    std::array<std::uint8_t, 2> identity{0x01, 0x04}; // an 82901, or the 3.5-inch 9121
    int units = kUnits;
    int cylinders = kCylinders;
    int heads = kHeads;
    int sectors = kSectors;

    [[nodiscard]] constexpr std::size_t disk_sectors() const {
      return static_cast<std::size_t>(cylinders) * static_cast<std::size_t>(heads) * static_cast<std::size_t>(sectors);
    }
    [[nodiscard]] constexpr std::size_t disk_bytes() const { return disk_sectors() * kSectorBytes; }
  };
  // The hard disk of a 9133XV, 14.5 MB: as its own ROM (09133-15520) names it at E002.
  static constexpr Model kHp9133xv{{0x01, 0x0F}, 1, 306, 6, 31};

  // A disk in a unit: the machine's slot owns the bytes (the model's disk_bytes() of them).
  struct Disk {
    std::vector<std::uint8_t> data;
    bool write_protected = false;
    std::vector<std::uint8_t> written; // the sectors written to since it came, a bit each

    [[nodiscard]] bool changed() const { return !written.empty(); }
    void note_written(std::size_t sector) {
      written.resize(std::max(written.size(), (data.size() / kSectorBytes + 7) / 8));
      written[sector / 8] |= static_cast<std::uint8_t>(1 << (sector % 8));
    }
  };

  explicit AmigoDrive(std::uint8_t address) : AmigoDrive(address, Model{}) {}
  AmigoDrive(std::uint8_t address, const Model& model) : model_(model), address_(address) {}

  [[nodiscard]] const Model& model() const { return model_; }

  void reset(); // power-on
  // Another disk in a unit, or none (nullptr).
  void insert(int unit, Disk* disk);
  // The same disk as a loaded state knows it: sync_state() follows.
  void reattach(int unit, Disk* disk) { disks_[static_cast<std::size_t>(unit)] = disk; }

  // The other parties' lines changed: what this one now puts on the cable.
  void update(const HpibLines& others);
  [[nodiscard]] const HpibLines& lines() const { return lines_; }

  // How many sectors have been read or written, ever: a drive light follows it.
  [[nodiscard]] std::uint64_t transfers() const { return transfers_; }

  // The last bytes that went over the cable, for looking at a conversation: the byte, and kLogAtn for a command,
  // kLogEoi for a message's last byte, kLogSent for one that the unit sent, kLogPoll for a parallel poll.
  static constexpr std::uint16_t kLogAtn = 0x100;
  static constexpr std::uint16_t kLogEoi = 0x200;
  static constexpr std::uint16_t kLogSent = 0x400;
  static constexpr std::uint16_t kLogPoll = 0x800; // not a byte: a parallel poll, 1 if the unit answered it
  static constexpr std::size_t kLogSize = 512;
  [[nodiscard]] std::span<const std::uint16_t> log() const { return log_; }
  [[nodiscard]] std::uint32_t logged() const { return logged_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Addressed : std::uint8_t { None, Listen, Talk, Untalk };
  enum class Sending : std::uint8_t { Nothing, Identity, Status, Address, Dsj, Sectors };
  enum class Receiving : std::uint8_t { Nothing, Command, Sectors, Clear };

  // Of the status's first byte.
  static constexpr std::uint8_t kNormal = 0x00;
  static constexpr std::uint8_t kIllegalOpcode = 0x01;
  static constexpr std::uint8_t kCylinderError = 0x07;
  static constexpr std::uint8_t kStatus2Error = 0x13; // the drive's own state: see the last byte
  static constexpr std::uint8_t kAttention = 0x1F;

  void note(std::uint8_t byte, std::uint16_t flags);
  void command_byte(std::uint8_t byte);
  bool ends_message() const;
  void data_byte(std::uint8_t byte, bool last);
  void secondary(std::uint8_t number);
  void run_command();
  void take_sector();
  void end_listening();
  void clear();
  void finish(std::uint8_t status); // a command is done: its status, DSJ and the parallel poll
  [[nodiscard]] Disk* disk() { return unit_ < model_.units ? disks_[unit_] : nullptr; }
  [[nodiscard]] bool ready_for_access(bool writing);
  [[nodiscard]] std::size_t sector_number() const;
  void next_sector();
  void load_sector();
  void start_sending(Sending what, std::size_t count);
  void sent_all();
  void fill_status();

  const Model model_;
  const std::uint8_t address_;
  std::array<Disk*, kUnits> disks_{};
  HpibLines lines_;

  // the interface
  bool atn_ = false;      // as last seen
  bool accepted_ = false; // the byte that DAV holds is taken
  bool offered_ = false;  // a byte of ours is on the cable
  bool listening_ = false;
  bool talking_ = false;
  Addressed last_primary_ = Addressed::None;
  Receiving receiving_ = Receiving::Nothing;
  Sending sending_ = Sending::Nothing;
  Sending report_ = Sending::Status; // what talk 08 gives: the status, or the address
  std::uint32_t send_at_ = 0;
  std::uint32_t send_count_ = 0;
  std::array<std::uint8_t, kSectorBytes> buffer_{}; // what is sent, or the sector being received
  std::uint32_t received_ = 0;
  std::array<std::uint8_t, 8> command_{};
  std::uint8_t command_bytes_ = 0;
  bool poll_answer_ = false;
  bool polled_ = false; // a poll is going on (for the log alone)

  // the unit
  std::uint8_t dsj_ = 2;
  std::uint8_t status_ = kNormal; // of the last command
  std::uint8_t unit_ = 0;
  std::array<std::uint8_t, kUnits> first_status_{1, 1}; // the disk was changed, or the power came on
  std::uint16_t cylinder_ = 0;
  std::uint8_t head_ = 0;
  std::uint8_t sector_ = 0;
  bool reading_ = false; // a Read command is in force: talk 00 sends sectors
  bool writing_ = false; // a Write command is: listen 00 takes them
  bool seek_check_ = false;
  std::uint64_t transfers_ = 0;

  std::array<std::uint16_t, kLogSize> log_{};
  std::uint32_t logged_ = 0;
};

} // namespace vitrine::devices
