// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/ide/atapi_cd.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Where a hard disk's sectors are kept, and its shape.
class IdeDisk {
public:
  static constexpr std::size_t kSector = 512;
  virtual ~IdeDisk() = default;
  [[nodiscard]] virtual int cylinders() const = 0;
  [[nodiscard]] virtual int heads() const = 0;
  [[nodiscard]] virtual int sectors() const = 0;
  virtual void read_sector(std::uint32_t block, std::span<std::uint8_t, kSector> data) = 0;
  virtual void write_sector(std::uint32_t block, std::span<const std::uint8_t, kSector> data) = 0;
};

// An IDE cable with its two drives, each a hard disk, an ATAPI CD-ROM drive or nothing (README.md): the registers, the
// interrupt line, and commands that take their time. Times are in clocks of the owner's choosing.
class IdeChannel {
public:
  static constexpr int kUnits = 2;

  // Status bits.
  static constexpr int kBusy = 0x80;
  static constexpr int kReady = 0x40;
  static constexpr int kSeekDone = 0x10;
  static constexpr int kDataRequest = 0x08;
  static constexpr int kError = 0x01;

  explicit IdeChannel(std::int64_t clocks_per_second);

  // What is on the cable; the disk is lent, and null takes the drive away.
  void connect_disk(int unit, IdeDisk* disk);
  void connect_cd(int unit, bool fitted);
  // The disc in a CD drive, lent. A different one makes the drive say that it has changed.
  void set_disc(int unit, const optical::CdImage* disc);
  [[nodiscard]] AtapiCd& cd(int unit) { return units_[static_cast<std::size_t>(unit)].cd; }

  void reset(std::int64_t clock); // the reset line; software resets come through the control register
  void run_to(std::int64_t clock);
  [[nodiscard]] std::int64_t next_event() const { return event_; }
  [[nodiscard]] bool interrupt() const;
  // A command is under way, for the machine's light.
  [[nodiscard]] bool active() const { return event_ != INT64_MAX || position_ < length_; }

  // The command block, registers 0 (data, 16 bits) to 7, and the control block's alternate status and device control.
  std::uint16_t read_data(std::int64_t clock);
  void write_data(std::uint16_t value, std::int64_t clock);
  std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value, std::int64_t clock);
  [[nodiscard]] std::uint8_t alternate_status() const;
  void write_control(std::uint8_t value, std::int64_t clock);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kMostMultiple = 16;
  static constexpr int kBufferBytes = kMostMultiple * static_cast<int>(IdeDisk::kSector);

  enum class Kind : std::uint8_t { None, Disk, Cd };
  // What happens when the time is up, or the buffer has been through.
  enum class Next : std::uint8_t {
    Idle,
    Finish,
    Fail,
    ReadBlock,
    SendBuffer,
    WriteBlock,
    Packet,
    SendPacketData,
    EndPacket
  };

  struct Unit {
    Kind kind = Kind::None;
    IdeDisk* disk = nullptr;
    AtapiCd cd;
    int heads = 0; // as the program has set them: INITIALIZE DEVICE PARAMETERS
    int sectors = 0;
    int multiple = 1;
    bool reverts = false; // a software reset puts the defaults back
    std::uint8_t status = 0;
    std::uint8_t error = 0;
    std::uint32_t last_block = 0; // where the heads are
  };

  Unit& selected() { return units_[static_cast<std::size_t>(device_ >> 4 & 1)]; }
  [[nodiscard]] const Unit& selected() const { return units_[static_cast<std::size_t>(device_ >> 4 & 1)]; }
  void set_defaults(Unit& unit);
  void restart(std::int64_t clock);
  void put_signature(const Unit& unit);
  void command(std::uint8_t value, std::int64_t clock);
  void disk_command(Unit& unit, std::uint8_t value, std::int64_t clock);
  void packet_command(Unit& unit, std::uint8_t value, std::int64_t clock);
  void after(std::int64_t delay, Next next, std::int64_t clock);
  void finish(Unit& unit);
  void fail(Unit& unit, int error);
  void raise();
  // The registers' sector, or false if there is none there.
  bool address(const Unit& unit, std::uint32_t& block) const;
  void set_address(const Unit& unit, std::uint32_t block);
  void start_transfer(Unit& unit, bool write, int each, std::int64_t clock);
  void read_block(Unit& unit);
  void write_block(Unit& unit);
  void expect_block(Unit& unit);
  void identify(Unit& unit);
  void run_packet(Unit& unit, std::int64_t clock);
  void offer_packet_data(Unit& unit);
  void buffer_done(std::int64_t clock);
  [[nodiscard]] std::int64_t microseconds(std::int64_t count) const { return clocks_per_second_ * count / 1'000'000; }

  std::int64_t clocks_per_second_;
  std::array<Unit, kUnits> units_{};
  std::int64_t event_ = INT64_MAX;
  Next next_ = Next::Idle;
  bool interrupt_ = false;
  bool interrupts_off_ = false;
  bool resetting_ = false;

  std::uint8_t features_ = 0;
  std::uint8_t count_ = 1;
  std::uint8_t sector_ = 1;
  std::uint8_t cylinder_low_ = 0;
  std::uint8_t cylinder_high_ = 0;
  std::uint8_t device_ = 0;

  // The sector buffer, and how much of it the program has had or given.
  std::vector<std::uint8_t> buffer_;
  int position_ = 0;
  int length_ = 0;
  std::uint32_t block_ = 0;
  int blocks_left_ = 0;
  int each_ = 1; // sectors to an interrupt
  bool writing_ = false;
  int packet_limit_ = 0; // bytes to an interrupt
};

} // namespace vitrine::devices
