// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/z80sio/z80sio.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// Mitsumi's 2.8" Quick Disk: one side of the disk is a single spiral track, read and written in one pass of about
// eight seconds while the motor runs, at 101,562.5 bits a second (6.5 MHz / 64), MFM recorded. There are no sectors
// and no seeking: the head starts at the outside when the motor starts and follows the spiral in; the drive reports
// "ready" while the head is inside the recording window. See README.md.
//
// The image is the spiral as the data bits the interface's data separator recovers, in recording order (each
// character least significant bit first, as the Z80 SIO shifts it). Three file formats load into it:
//   - FlashFloppy's `.qd` (Keir Fraser, public domain): the raw MFM cells of the whole spiral and its recording
//     window;
//   - `.qdf` ("-QD format-"): the data bytes of the recording window, 81,920 of them, as Sharp MZ emulators write;
//   - Unicard's `.mzq`: the blocks alone (sync, &A5, the block, "CRC"), rebuilt here into a spiral with the gaps,
//     sync characters and CRCs the MZ's ROM writes.
struct QuickDiskImage {
  enum class Format : std::uint8_t { kQd, kQdf, kMzq };

  std::vector<std::uint8_t> bits;  // the whole spiral, one bit an element (0 or 1)
  std::uint32_t window_start = 0;  // the recording window, in bits: the drive is ready from here...
  std::uint32_t window_end = 0;    // ...to here
  bool write_protected = false;
  Format format = Format::kQdf;
  // A `.qd`'s header (everything before its track's cells) and which cell of each pair carried the data, kept so it
  // writes back as it came.
  std::vector<std::uint8_t> qd_header;
  std::uint8_t qd_phase = 0;
};

// The data rate: 6.5 MHz / 64 = 101,562.5 bits a second, kept as the exact fraction 13,000,000 / 128.
inline constexpr std::int64_t kQuickDiskBitRateNumerator = 13'000'000;
inline constexpr std::int64_t kQuickDiskBitRateDenominator = 128;

// Reads a Quick Disk image by its contents (a `.qd`'s signature, a `.qdf`'s "-QD format-") or, failing that, its
// extension ("mzq"). Returns nothing for anything it can't read.
[[nodiscard]] std::optional<QuickDiskImage> read_quick_disk(std::span<const std::uint8_t> data,
                                                           std::string_view extension);
// Writes an image back in its own format (`.mzq` images write back as `.qdf`, which holds everything they can).
[[nodiscard]] std::vector<std::uint8_t> write_quick_disk(const QuickDiskImage& image);
// The extension write_quick_disk's output should carry.
[[nodiscard]] std::string quick_disk_extension(const QuickDiskImage& image);
// A blank, unformatted disk: the spiral as FlashFloppy's Blank.qd has it, with the same recording window.
[[nodiscard]] QuickDiskImage blank_quick_disk();
// The CRC both Quick Disk ROMs check: CRC-16, least significant bit first, from zero, over the &A5 (or &AA) mark and
// the block. Exposed for the image formats and tests.
[[nodiscard]] std::uint16_t quick_disk_crc(std::span<const std::uint8_t> bytes);

// The drive: the motor, the head's place on the spiral, and the lines a host reads.
class QuickDiskDrive {
public:
  void insert(QuickDiskImage image);
  void eject();
  [[nodiscard]] bool inserted() const { return inserted_; }
  [[nodiscard]] bool write_protected() const { return image_.write_protected; }
  [[nodiscard]] const QuickDiskImage& image() const { return image_; }
  [[nodiscard]] bool dirty() const { return dirty_; }

  // /MOTOR ON. Turning the motor off parks the head back at the spiral's start, as the drive's mechanism does.
  void set_motor(bool on);
  [[nodiscard]] bool motor() const { return motor_; }
  // /READY: the head is inside the recording window (the MZ's ROM calls it HOME).
  [[nodiscard]] bool ready() const;
  // Whether the head is moving over the disk (the read clock runs, and a write records).
  [[nodiscard]] bool running() const { return inserted_ && motor_ && position_ < image_.bits.size(); }
  // The bit under the head; then the head moves one bit on, recording `write_bit` first when the write gate is on.
  bool step(bool write_gate, bool write_bit);
  [[nodiscard]] std::uint32_t position() const { return position_; }

  void sync_state(emu::StateArchive& ar);

private:
  QuickDiskImage image_;
  std::vector<std::uint8_t> original_bits_;  // the bits as inserted, which a state saved before any write restores
  bool inserted_ = false;
  bool motor_ = false;
  bool dirty_ = false;
  std::uint32_t position_ = 0;
};

// The interface both machines use (Sharp's MZ-1E14 and the MZ-800/1500's, and Radofin's Aquarius Quick Disk): a
// Z80 SIO whose channel A carries the data and whose modem lines carry the drive's (Bernd Krueger-Knauber's
// disassembly of the MZ-1E14, and AQ-DOS's own code):
//   RxD A / RxC A   the drive's read data and the separator's recovered clock
//   TxD A           write data; TxC A runs at 6.5 MHz / 64
//   RTS A           write gate
//   CTS A           write protect (active: the disk can be written)
//   DCD A           the disk-in switch
//   DCD B           ready (the head inside the recording window)
//   DTR B           motor on
// Its four ports, in this order from the base: channel A data, channel B data, channel A control, channel B
// control. The host calls advance() with its own clock before each access and at the end of each frame.
class QuickDiskInterface {
public:
  explicit QuickDiskInterface(std::int64_t cpu_hz) : cpu_hz_(cpu_hz) {}

  void reset();
  // Runs the drive and the SIO's channel A up to `cycle` (the host CPU's cycle count).
  void advance(std::int64_t cycle);
  // The four ports (offset 0-3 from the base).
  [[nodiscard]] std::uint8_t read(int offset, std::int64_t cycle);
  void write(int offset, std::uint8_t value, std::int64_t cycle);
  [[nodiscard]] std::uint8_t peek(int offset) const;

  QuickDiskDrive& drive() { return drive_; }
  [[nodiscard]] const QuickDiskDrive& drive() const { return drive_; }
  [[nodiscard]] const Z80Sio& sio() const { return sio_; }
  // For DriveActivity and the drive light.
  [[nodiscard]] bool motor() const { return drive_.motor(); }

  void sync_state(emu::StateArchive& ar);

private:
  void update_lines();

  Z80Sio sio_;
  QuickDiskDrive drive_;
  std::int64_t cpu_hz_;
  std::int64_t last_cycle_ = 0;
  // Exact timing in integers: each CPU cycle adds 13,000,000; a bit passes every 128 x cpu_hz.
  std::int64_t bit_clock_ = 0;
};

} // namespace vitrine::devices
