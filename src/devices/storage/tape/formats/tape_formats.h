// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::devices {

// A tape image that could not be read; the message is for the user.
class TapeFormatError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// Each reader turns a whole image into its blocks, timed in 3.5 MHz T-states, and throws
// TapeFormatError on a malformed file.
[[nodiscard]] std::vector<TapeBlock> read_tap(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_tzx(std::span<const std::uint8_t> data);  // also the CPC's .cdt
[[nodiscard]] std::vector<TapeBlock> read_tzx(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_pzx(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<TapeBlock> read_pzx(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_csw(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<TapeBlock> read_csw(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_wav(std::span<const std::uint8_t> data);
// How far the signal must go past the middle to count as having changed: a share of its recent peaks, and of the whole
// recording's largest. kFineWav follows weak waves that ride on strong ones, and takes loud hiss for signal too.
// kWavSlope goes by the signal's rise and fall over so many seconds instead: where the weak waves lie wholly on one side.
struct WavReading {
  double recent = 0.1;
  double overall = 0.15;
  double slope = 0;
};
inline constexpr WavReading kFineWav{0.03, 0.03};
inline constexpr WavReading kWavSlope{0.1, 0.1, 90e-6};
[[nodiscard]] std::vector<TapeBlock> read_wav(std::span<const std::uint8_t> data, WavReading reading = {});
// UEF, the Acorn machines' tape image (gzipped or not): its chunks as FSK pulses (a 1 is two cycles of
// 2400 Hz, a 0 one of 1200 Hz, at 1200 baud; four times as many at 300), carrier tones and gaps.
[[nodiscard]] bool is_uef(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<TapeBlock> read_uef(std::span<const std::uint8_t> data);

// The Dragon's and the Tandy Color Computer's CAS: the BASIC ROM's bytes, each bit one cycle of ~1200 Hz (0) or
// ~2400 Hz (1), as XRoar times them; one block per ROM block (named from its namefile block). CAS has no
// signature: is_cas looks for the leader and sync byte at the start.
[[nodiscard]] bool is_cas(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<TapeBlock> read_cas(std::span<const std::uint8_t> data);

// The MSX's CAS: the BIOS's bytes with an 8-byte marker where each header was (on an 8-byte boundary). Played as
// the BIOS records it: FSK at 1200 baud (a 0 one cycle of 1200 Hz, a 1 two of 2400 Hz; a start bit, eight bits,
// two stop bits), each block after a pause and a 2400 Hz header (long before a file's first block). One block per
// marker, its bytes in `data`.
[[nodiscard]] bool is_msx_cas(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<TapeBlock> read_msx_cas(std::span<const std::uint8_t> data);

// The Spectravideo SVI-318/328's CAS: the machine's bytes behind 17-byte &55/&7F block markers, played as the
// machine records them (a 0 one cycle of 1200 Hz, a 1 one of 2400 Hz; a header of "0"/"1" pairs before each block,
// MAME's svi_cas wave).
[[nodiscard]] bool is_svi_cas(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<TapeBlock> read_svi_cas(std::span<const std::uint8_t> data);

// The Radio-86RK family's RK cassettes: MAME's rk_cas.cpp waveform. A file is 256 zero header bytes,
// then (for the rk variants) a sync byte &E6, then the data bytes, each byte sent most significant bit
// first as two equal half-bits of `bitsize` samples at 44 kHz (a 1 is high then low, a 0 low then
// high). Rk20 is the usual .rk/.rkr/.rka/.rku/.rks/.rko/.rkp (20 samples a half-bit), Rk22 the .rkm
// (22) and Rk60 the .rk8 (60); Gam is the .gam/.g16/.pki (20 samples, no sync byte). Rk14 and Rk10 are the speeds of
// the UT-88's first module and of the Kristall-2. One block
// carries the whole waveform; its `data` holds the image's bytes for loader acceleration.
enum class RkFormat : std::uint8_t { Rk20, Rk22, Rk60, Gam, Rk14, Rk10 };
[[nodiscard]] std::vector<TapeBlock> read_rk_cas(std::span<const std::uint8_t> data, RkFormat format);

// C64 TAP ("C64-TAPE-RAW", versions 0-2): each pulse is the time between two falling edges of the
// datasette's read line, in units of 8 cycles of the clock it was recorded at (its header names PAL, NTSC or
// PAL-N); version 1 gives long pulses in cycles, version 2 (the C16's) half pulses.
[[nodiscard]] bool is_c64_tap(std::span<const std::uint8_t> data);
// Its pulses, in cycles of a CPU running at `cpu_hz` (scaled by time from the clock it was recorded at).
[[nodiscard]] std::vector<std::uint32_t> read_c64_tap_pulses(std::span<const std::uint8_t> data, std::uint32_t cpu_hz);
// Pulses (CPU cycles) as a deck's blocks: each pulse a falling edge, then the line low for the first half and
// high for the second; periods in 3.5 MHz T-states chosen so a deck scaling them by cpu_hz / 3.5 MHz gets each
// half back exactly. A new block starts at each gap of a tenth of a second or more (shown as a pause), and the
// blocks are named by the KERNAL's records found in them (cbm_tape.h).
[[nodiscard]] std::vector<TapeBlock> c64_tape_blocks(std::span<const std::uint32_t> pulses, std::uint32_t cpu_hz);
[[nodiscard]] std::vector<TapeBlock> read_c64_tap(std::span<const std::uint8_t> data, std::uint32_t cpu_hz);

// ---- writing a tape out (decision 20: a tape recorded on, kept as a file) ----

// The whole tape as the deck plays it: each run of one level and how long it lasts (3.5 MHz T-states), runs of
// the same level joined. A period takes the level its block gives it at the edge that starts it, or toggles
// (as TapeDeck::ear_bit), a block's first period too.
struct SignalRun {
  std::int64_t tstates = 0;
  bool level = false;
};
[[nodiscard]] std::vector<SignalRun> tape_signal(const std::vector<TapeBlock>& blocks);
// The tape as a CSW (version 1, RLE, 44.1 kHz): its pulses only (what any block's structure was is not kept),
// which the Spectrum, CPC, SAM and BBC emulators read.
[[nodiscard]] std::vector<std::uint8_t> write_csw(const std::vector<TapeBlock>& blocks);
// The tape as a C64 TAP (version 1, PAL): each pulse, a low half and a high half, in units of 8 cycles at
// `cpu_hz` (long ones as cycles after a 0); the inverse of read_c64_tap.
[[nodiscard]] std::vector<std::uint8_t> write_c64_tap(const std::vector<TapeBlock>& blocks, std::uint32_t cpu_hz);

// Identifies the format by content (TZX/CDT, PZX, CSW, WAV, UEF signatures), falling back to .tap,
// which has none.
[[nodiscard]] std::vector<TapeBlock> read_tape(std::span<const std::uint8_t> data);

namespace tape_detail {

// Little-endian reads that throw TapeFormatError rather than run off the end.
std::uint16_t word(std::span<const std::uint8_t> d, std::size_t at);
std::int32_t int32(std::span<const std::uint8_t> d, std::size_t at);
std::uint8_t byte(std::span<const std::uint8_t> d, std::size_t at);
std::string ascii(std::span<const std::uint8_t> d, std::size_t at, std::size_t length);
std::vector<std::uint8_t> bytes(std::span<const std::uint8_t> d, std::size_t at, std::size_t length);

// Milliseconds to 3.5 MHz T-states at the Spectrum's frame rate (69888 x 50 per second).
inline int translate_pause(int ms) { return static_cast<int>(ms * (69888.0 * 50.0 / 1000.0)); }

// The .tap description entries for a standard data block (header/data/other).
void describe_tap_block(TapeBlock& block, std::span<const std::uint8_t> payload);

// Decompresses CSW v2 pulse data (RLE copy or Z-RLE, a zlib stream) into `out`, the whole stream (`pulses` is
// the count of pulses in it, not its length in bytes).
void csw_v2_pulses(std::span<const std::uint8_t> src, std::vector<std::uint8_t>& out, int compression, int pulses);

} // namespace tape_detail

} // namespace vitrine::devices
