// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/session.h"
#include "jukebox/rip/rip.h"

#include <array>
#include <atomic>
#include <bitset>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::jukebox {

// A tune found by watching a C64 play (docs/jukebox.md §5.2's Method B, for the SID): the routine its interrupt
// calls each frame to write the SID, the machine's RAM before that routine's first call, and what it wrote frame by
// frame, to check the rip against.
struct RippedSid {
  std::string source;                 // which medium it came from, when a set was scanned
  std::uint64_t first_frame = 0;      // the machine's frame its player first wrote the SID
  std::vector<std::uint16_t> path;    // every routine from the interrupt's handler to the SID writes
  std::uint16_t play = 0;             // the routine on the path that plays it (after verify(): the best)
  std::vector<std::uint8_t> memory;   // the 64K of RAM as that frame began
  std::array<std::uint8_t, 25> start_registers{};  // the SID's registers then (as written)
  // A second start, a few frames on: the game may call its music's INIT in that first frame, after the frame began,
  // so the first start's player hasn't a song yet. `later_offset`: that start's place in `registers`. verify() keeps
  // whichever start plays back better (and then `memory` is it, and `registers` starts there).
  std::vector<std::uint8_t> later_memory;
  std::array<std::uint8_t, 25> later_registers{};
  std::size_t later_offset = 0;
  std::uint8_t port = 0x37;           // the 6510's $01 while it played
  bool raster = true;                 // its interrupt is the VIC-II's raster one (the screen's rate), else a CIA's
  std::uint16_t cia_timer = 0;        // CIA1's timer A latch then (a CIA tune's rate)
  bool ntsc = false, mos8580 = false;
  // the SID's registers at each frame's end from first_frame, as the game played it
  std::vector<std::array<std::uint8_t, 25>> registers;
  // RAM the interrupt's code used while it played: 256 pages, and below $0800 each byte (zero page, the OS area)
  std::bitset<256> pages_used;
  std::bitset<0x800> low_used;
  // ... and what the whole interrupt used (its handler with everything it called): for the handler itself as PLAY,
  // when the routine it calls doesn't play on its own (the handler keeps the tempo)
  std::bitset<256> irq_pages_used;
  std::bitset<0x800> irq_low_used;
  // after verify(): the share of frames the PSID reproduces (0-1), and the PSID itself
  double match = 0;
  bool verified = false;
  std::vector<std::uint8_t> psid;
};

// Watches a Session running a C64 and collects the tunes its interrupt plays on the SID. Construct it once the
// machine is made; call frame_done() after each frame. The hooks come off when it goes; the machine is never
// changed.
class SidRipper {
public:
  explicit SidRipper(host::Session& session);
  ~SidRipper();
  SidRipper(const SidRipper&) = delete;
  SidRipper& operator=(const SidRipper&) = delete;

  void frame_done();
  // Tunes that have played for long enough to be taken; the last may still be growing its register log.
  [[nodiscard]] const std::vector<RippedSid>& tunes() const { return tunes_; }

  // SID writes seen: from interrupt code, and from the main program; interrupts taken.
  struct Counts {
    std::uint64_t interrupt_writes = 0, other_writes = 0, interrupts = 0;
  };
  [[nodiscard]] const Counts& counts() const { return counts_; }

  std::uint32_t settle_frames = 50 * 3;
  std::uint32_t log_frames = 50 * 10;  // a tune's register log is kept this long, to check the rip against

private:
  struct Frame {
    std::uint16_t entry;
    std::uint16_t sp;
    bool interrupt;
  };
  void step(std::uint16_t pc, std::uint16_t sp, bool interrupt);
  void io_write(std::uint16_t address, std::uint8_t value);
  void ram_access(std::uint16_t address);
  [[nodiscard]] std::optional<std::vector<std::uint16_t>> interrupt_path() const;
  [[nodiscard]] bool in_interrupt() const;
  void add_used(RippedSid& tune) const;

  host::Session& session_;
  emu::MemoryDomain* ram_ = nullptr;
  std::vector<Frame> stack_;
  std::uint16_t prev_sp_ = 0x1FF;
  std::array<std::uint8_t, 25> registers_{};
  std::uint8_t vic_irq_enable_ = 0;
  std::uint16_t cia_latch_ = 0;

  // this frame: the SID writes' path, from the interrupt handler that wrote most (a game may run several raster
  // interrupts a frame, each its own handler, one of them playing the music)
  struct Group {
    std::vector<std::uint16_t> path;
    std::size_t writes = 0;
  };
  std::vector<Group> frame_groups_;
  std::vector<std::uint16_t> frame_path_;
  bool frame_wrote_ = false;
  // the RAM each routine the interrupt's handler calls used (by its entry): a tune keeps its player's
  struct Used {
    std::bitset<256> pages;
    std::bitset<0x800> low;
  };
  std::vector<std::pair<std::uint16_t, Used>> frame_used_;
  Counts counts_;

  // the tune being followed
  std::vector<std::uint16_t> current_path_;
  std::size_t current_index_ = 0;  // its place in tunes_, once taken
  bool current_taken_ = false;
  RippedSid current_;
  std::uint32_t quiet_frames_ = 0;

  std::vector<std::uint8_t> previous_ram_;
  std::array<std::uint8_t, 25> previous_registers_{};
  std::vector<RippedSid> tunes_;
};

// The PSID of a ripped tune, `play` as its player: its memory from the lowest page the player used to the highest
// (above the OS area), an INIT that puts back the zero page and OS-area bytes it used, the SID's registers and a CIA
// tune's timer, and a PLAY that calls the player with the game's memory configuration. Empty if it can't be made
// (no free page for the INIT and PLAY, or the player under the I/O area).
[[nodiscard]] std::vector<std::uint8_t> make_psid(const RippedSid& tune, std::uint16_t play, const std::string& name,
                                                  const std::string& author = {});
// Plays the tune's PSID in the jukebox with each routine on its path as PLAY, against the game's register log: keeps
// the best (`play`, `match`, `psid`).
void verify(RippedSid& tune, const std::string& name, const host::SessionOptions& jukebox_session = {});

struct SidRipOptions {
  std::uint32_t max_frames = 50 * 90;  // how long to let it run, looking (after it has loaded)
  std::size_t stop_after = 1;          // stop once this many tunes are found (0: run to max_frames)
  host::SessionOptions session;          // firmware and messages, for the C64
  host::SessionOptions jukebox_session;  // and for the jukebox, which plays the rips to check them
  std::function<void(const std::string&)> progress;
  const std::atomic<bool>* cancel = nullptr;
  std::string model = "C64Pal";
  // at the end of the run: what was seen (SID writes from interrupts and the main program, interrupts taken)
  std::function<void(std::uint64_t, std::uint64_t, std::uint64_t)> counts;
  // every half second of the machine's time: frames run and tunes found so far
  std::function<void(std::uint64_t frames, std::size_t tunes)> on_frames;
};

// Whether a medium is the C64's: a disk (D64, G64, D71, G71, D81, NIB, NBZ, P64), a program (PRG, P00, T64), a cartridge
// (CRT), or a tape whose header says it is a C64 TAP (a Spectrum's .tap is not).
[[nodiscard]] bool is_c64_medium(const std::string& name, std::span<const std::uint8_t> data);
// The same for a file: a zip by its entries. False if it can't be read.
[[nodiscard]] bool is_c64_path(const std::filesystem::path& file);

// Whether a rip is worth keeping: its PSID reproduces at least 90% of the game's frames.
[[nodiscard]] inline bool can_export(const RippedSid& tune) { return !tune.psid.empty() && tune.match >= 0.9; }

// Loads a disk, tape, program or cartridge into a C64 (Commodore's ROMs, started as it would be), runs it unthrottled
// while a SidRipper watches, and verifies each tune it finds by playing its PSID. Throws if it can't be loaded.
[[nodiscard]] std::vector<RippedSid> rip_c64_media(const std::filesystem::path& file, const SidRipOptions& options);
// The same for media already read (a running machine's: each `name` gives its kind by extension), each put in the
// slot that takes it, the first there inserted and the rest queued. `game` names the PSIDs (else the first's name).
[[nodiscard]] std::vector<RippedSid> rip_c64_images(std::vector<NamedMedium> media, const SidRipOptions& options,
                                                    const std::string& game = {});

} // namespace vitrine::jukebox
