// SPDX-License-Identifier: GPL-3.0-or-later AND ISC AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/{bus-internal,bus-external,io-internal,io-external,mcd,timer}.cpp (the
// maps, the registers, the subcode's place), Copyright (c) 2004-2025 ares team, Near et al
//
// Derived from: krikzz/mega-ed-pub @ 80708bec1c fpga/mapper/lib_mcd/{mcd,wram_ctrl,cdc,cdd,irq_ctrl,var}.sv (who has
// the word RAM and who waits for it, the interrupts, the copying out of the decoder, the timers, what registers read
// as), Copyright (c) 2026 krikzz

// The second processor's map:
//   000000h  512K, which the console can look into 128K at a time while this processor is stopped
//   080000h  the word RAM: 256K while it is this side's, or half of it with a dot to each byte
//   0C0000h  half of the word RAM, while each side has one
//   FD0000h  in a LaserActive, the player's registers, on the odd addresses
//   FE0000h  8K with a battery, on the odd addresses
//   FF0000h  the sound chip, on the odd addresses
//   FF8000h  the gate array's registers, with the drive, the decoder and the graphics processor

#include "cores/megadrive/mega_cd.h"

#include "Moira.h"
#include "common/least.h"
#include "cores/megadrive/cd_drive.h"
#include "cores/megadrive/rotation.h"
#include "devices/sound/rf5c68/rf5c68.h"
#include "devices/storage/optical/laserdisc/laser_player.h"
#include "devices/storage/optical/lc8951/lc8951.h"

#include <algorithm>
#include <array>
#include <limits>
#include <numeric>
#include <optional>
#include <string_view>
#include <utility>

namespace vitrine::cores {
namespace megacd {

using devices::Lc8951;
using devices::Rf5c68;
using megadrive::CdDrive;
using megadrive::MegaCd;
using megadrive::Rotation;

constexpr int kClock = 12'500'000;
constexpr int kConsoleClocks = 7; // of its crystal, a cycle
constexpr int kTimerClocks = 384; // the timers' and the sound chip's step
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
constexpr std::uint16_t kNothing = 0xFFFF;
constexpr std::uint32_t kPlayer = 0xFD0000;
constexpr std::size_t kProgramWords = 0x40000;
constexpr std::size_t kWindowWords = 0x10000; // of the program RAM, that the console sees

// The disc's times are in thirds of a clock: 75 blocks in a second.
constexpr int kThirds = 3;
constexpr int kBlockThirds = kClock / 25;
// 44100 samples in a second: 441 in 125000 clocks
constexpr int kSampleGroup = 441;
constexpr int kSampleGroupClocks = 125'000;

class Processor;

} // namespace megacd

namespace megadrive {

using devices::Lc8951;

class MegaCd::Unit final {
public:
  Unit(std::span<const std::uint8_t> bios, int crystal, devices::StereoSynth& synth, bool laser);
  ~Unit();

  // ---- the console's side ----
  void power_on(std::int64_t now, bool cold);
  void run_to(std::int64_t now);
  void play_to(std::int64_t now);
  std::uint16_t read(std::uint32_t address, std::uint16_t open, std::int64_t now);
  void write(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now);
  std::uint16_t read_register(std::uint32_t address, std::int64_t now);
  void write_register(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now);
  void sync_state(emu::StateArchive& archive);

  // ---- the second processor's bus ----
  void advance(int cycles);
  std::uint16_t bus_read(std::uint32_t address, int lanes);
  void bus_write(std::uint32_t address, std::uint16_t value, int lanes);
  [[nodiscard]] std::uint16_t peek(std::uint32_t address) const;
  void acknowledge(int level);

  std::vector<std::uint16_t> bios_;
  std::vector<std::uint16_t> program_ = std::vector<std::uint16_t>(megacd::kProgramWords);
  std::array<std::uint16_t, Rotation::kWords> words_{};
  std::array<std::uint8_t, kBackupBytes> backup_{};
  CdDrive drive_;
  std::optional<devices::optical::LaserPlayer> player_; // of a LaserActive
  devices::Rf5c68 samples_{devices::Rf5c68::Part::Rf5c164};
  std::uint16_t copied_ = 0; // the last word that the console's side read of the word RAM
  std::int64_t frame_start_ = 0;
  int disc_gain_ = 128;

private:
  // ---- the interrupts, by their levels ----
  enum Interrupt : std::uint8_t { kRotation = 1, kConsole = 2, kTimer = 3, kDrive = 4, kDecoder = 5, kSubcode = 6 };

  // Where the decoder's bytes go.
  enum Destination : std::uint8_t {
    kToConsole = 2,
    kToProcessor = 3,
    kToSamples = 4,
    kToProgram = 5,
    kToWords = 7,
  };

  [[nodiscard]] std::int64_t own_time(std::int64_t console) const {
    return console / console_part_ * own_part_ + console % console_part_ * own_part_ / console_part_;
  }
  [[nodiscard]] std::int64_t console_time(std::int64_t own) const {
    return own / own_part_ * console_part_ + own % own_part_ * console_part_ / own_part_;
  }

  [[nodiscard]] bool stopped() const { return !released_ || held_; }
  void start_processor();
  void skip_to(std::int64_t end);
  void run_events();
  void find_next_event();
  void raise(int level);
  void set_level();
  void check_decoder();

  // ---- the word RAM ----
  [[nodiscard]] bool words_here() const { return split_ || given_; }
  [[nodiscard]] std::size_t half_index(std::uint32_t word, bool console) const {
    return (static_cast<std::size_t>(word) & 0xFFFF) * 2 + ((returned() == console) ? 1U : 0U);
  }
  [[nodiscard]] bool returned() const { return split_ ? second_half_ : !given_; }
  [[nodiscard]] std::size_t console_word(std::uint32_t address) const;
  std::uint16_t read_words(std::uint32_t address);
  void write_words(std::uint32_t address, std::uint16_t value, int lanes);
  void wait_for_rotation(std::uint32_t address);

  // ---- the registers ----
  [[nodiscard]] std::uint16_t memory_mode(bool console) const;
  [[nodiscard]] std::uint16_t transfer_state() const;
  std::uint16_t read_own_register(std::uint32_t reg, int lanes);
  void write_own_register(std::uint32_t reg, std::uint16_t value, int lanes);
  [[nodiscard]] std::uint16_t font_dots(std::uint32_t reg) const;
  void reset_drive();
  void step_transfer();
  void take_subcode();
  void play_disc(std::int64_t end);
  void write_samples(int address, std::uint8_t value);

  devices::StereoSynth& synth_;
  std::int64_t own_part_;
  std::int64_t console_part_;
  std::unique_ptr<megacd::Processor> cpu_;
  Lc8951 decoder_;
  Rotation rotation_{words_};

  std::int64_t clock_ = 0;
  std::int64_t reached_ = 0; // the console's time that it has run to
  std::int64_t next_event_ = 0;
  int stolen_ = 0; // clocks, by the copying

  // The console's registers
  bool released_ = false; // from reset
  bool held_ = false;     // the console has the bus
  std::uint16_t line_vector_ = 0xFFFF;
  std::uint8_t window_ = 0;
  std::uint8_t protected_ = 0; // of the program RAM, by 512 bytes
  std::array<std::uint8_t, 2> flags_{};
  std::array<std::uint16_t, 8> commands_{};
  std::array<std::uint16_t, 8> answers_{};

  // The word RAM: whole, it is one side's; split, each has a half.
  bool split_ = false;
  bool given_ = false;      // whole: to this side
  bool second_half_ = true; // split: the console has the odd words' half
  bool swap_asked_ = false; // split: by the console
  std::uint8_t priority_ = 0;
  // An instruction that the memory's other owner holds up
  bool waiting_ = false;
  bool snapshot_ = false;
  struct LateWrite {
    std::uint32_t address = 0;
    std::uint16_t value = 0;
    std::uint8_t lanes = 0;
  };
  std::array<LateWrite, 32> late_{}; // more than MOVEM writes at once
  std::size_t late_count_ = 0;

  // Interrupts
  std::uint8_t enabled_ = 0;
  std::uint8_t pending_ = 0;
  std::uint8_t level_ = 0;
  bool decoder_line_ = false;

  // The decoder's transfer
  std::uint8_t decoder_register_ = 0;
  std::uint8_t destination_ = 0;
  std::uint32_t transfer_address_ = 0;
  std::uint16_t transfer_word_ = 0;
  bool transfer_ended_ = false;
  bool transfer_ready_ = false;
  std::int64_t transfer_at_ = megacd::kNever;

  // Times; the disc's in thirds of a clock
  std::int64_t stopwatch_ = 0;
  std::int64_t timer_at_ = megacd::kNever;
  std::uint8_t timer_ = 0;
  std::uint8_t timer_from_ = 0;
  std::int64_t rotation_at_ = megacd::kNever;
  std::int64_t drive_at_ = 0;
  std::int64_t block_at_ = megacd::kNever;
  std::int64_t block_end_ = megacd::kNever;
  std::int64_t drive_ready_ = 0; // after its reset
  std::int64_t sample_count_ = 0;
  CdDrive::Sample heard_{};

  bool drive_clock_ = false; // the drive's processor may talk
  CdDrive::Nibbles command_{};
  std::uint16_t fader_ = 0;
  std::array<std::uint16_t, 64> subcode_{};
  std::uint8_t subcode_at_ = 0;
  std::uint16_t lights_ = 0;
  std::uint8_t font_colours_ = 0;
  std::uint16_t font_ = 0;
};

} // namespace megadrive

namespace megacd {

using Unit = MegaCd::Unit;

class Processor final : public Moira {
public:
  explicit Processor(Unit& unit) : unit_(unit) {}

  using Moira::sync;

  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      flags |= State::HALTED; // a second fault while the first is taken
      setPC(getPC0());
    }
  }

  // What an instruction of the 68000 changes, to take one back: by hand, as Moira's own copy is far too slow to be made
  // before each.
  void keep() { kept_ = {reg, queue, flags, readBuffer, writeBuffer, fcl, fcSource, ipl}; }
  void take_back() {
    reg = kept_.registers;
    queue = kept_.queue;
    flags = kept_.flags;
    readBuffer = kept_.read_buffer;
    writeBuffer = kept_.write_buffer;
    fcl = kept_.function_code;
    fcSource = kept_.function_source;
    ipl = kept_.level;
  }

  Unit& unit_;

private:
  struct Kept {
    Registers registers;
    PrefetchQueue queue;
    int flags = 0;
    std::uint16_t read_buffer = 0;
    std::uint16_t write_buffer = 0;
    std::uint8_t function_code = 0;
    std::uint8_t function_source = 0;
    std::uint8_t level = 0; // so that a new one is noticed again
  };
  Kept kept_{};
};

struct CpuArchive {
  emu::StateArchive& archive;

  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

Unit& unit(const Moira& cpu) { return static_cast<const Processor&>(cpu).unit_; }

void Moira::sync(int cycles) {
  clock += cycles;
  unit(*this).advance(cycles);
}
std::uint8_t Moira::read8(std::uint32_t address) const {
  const bool odd = (address & 1) != 0;
  const std::uint16_t word = unit(*this).bus_read(address, odd ? 1 : 2);
  return static_cast<std::uint8_t>(odd ? word & 0xFF : word >> 8);
}
std::uint16_t Moira::read16(std::uint32_t address) const { return unit(*this).bus_read(address, 3); }
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const {
  unit(*this).bus_write(address, static_cast<std::uint16_t>((value << 8) | value), (address & 1) != 0 ? 1 : 2);
}
void Moira::write16(std::uint32_t address, std::uint16_t value) const { unit(*this).bus_write(address, value, 3); }
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value & 0xFFFF));
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const { return unit(*this).peek(address); }
IrqMode Moira::readIrqVector(std::uint8_t level, std::uint8_t* /*vector*/) const {
  unit(*this).acknowledge(level);
  return IrqMode::AUTO;
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

} // namespace megacd

namespace megadrive {

using namespace megacd;

namespace {

void put_lanes(std::uint16_t& word, std::uint16_t value, int lanes) {
  const unsigned mask = ((lanes & 2) != 0 ? 0xFF00U : 0U) | ((lanes & 1) != 0 ? 0x00FFU : 0U);
  word = static_cast<std::uint16_t>((word & ~mask) | (value & mask));
}

} // namespace

MegaCd::Unit::Unit(std::span<const std::uint8_t> bios, int crystal, devices::StereoSynth& synth, bool laser)
    : synth_(synth), own_part_(std::int64_t{kClock} * kConsoleClocks), console_part_(crystal),
      cpu_(std::make_unique<Processor>(*this)) {
  const std::int64_t common = std::gcd(own_part_, console_part_);
  own_part_ /= common;
  console_part_ /= common;
  // A dump may have the bytes of each word the other way round: the header says "SEGA".
  constexpr std::size_t kHeader = 0x100;
  const std::size_t swap = bios.size() > kHeader && bios[kHeader] == 'E' ? 1 : 0;
  bios_.resize(kBiosBytes / 2, kNothing);
  for (std::size_t index = 0; index + 1 < std::min(bios.size(), kBiosBytes); index += 2) {
    bios_[index / 2] = static_cast<std::uint16_t>(bios[index ^ swap] << 8 | bios[index ^ swap ^ 1]);
  }
  samples_.set_time_base(static_cast<int>(console_part_), static_cast<int>(own_part_));
  if (laser) {
    player_.emplace(drive_);
  }
}

MegaCd::Unit::~Unit() = default;

// ---- power and time ----
void MegaCd::Unit::power_on(std::int64_t now, bool cold) {
  play_to(now);
  if (cold) {
    std::ranges::fill(program_, std::uint16_t{0});
    words_.fill(0);
    std::ranges::fill(samples_.memory(), std::uint8_t{0});
    line_vector_ = kNothing;
    copied_ = 0;
  }
  reached_ = now;
  clock_ = own_time(now);
  stolen_ = 0;
  released_ = held_ = false;
  window_ = 0;
  protected_ = 0;
  flags_ = {};
  commands_ = {};
  answers_ = {};
  split_ = given_ = swap_asked_ = false;
  second_half_ = true;
  priority_ = 0;
  waiting_ = snapshot_ = false;
  late_count_ = 0;
  enabled_ = pending_ = level_ = 0;
  decoder_register_ = destination_ = 0;
  transfer_address_ = 0;
  transfer_word_ = 0;
  timer_ = timer_from_ = 0;
  timer_at_ = kNever;
  stopwatch_ = clock_;
  rotation_.reset();
  rotation_at_ = kNever;
  samples_.reset();
  sample_count_ = clock_ / kSampleGroupClocks * kSampleGroup;
  command_ = {};
  subcode_ = {};
  subcode_at_ = 0;
  lights_ = 0;
  font_colours_ = 0;
  font_ = 0;
  fader_ = 0x4000;
  reset_drive();
  drive_ready_ = clock_;
  if (player_) {
    player_->power_on();
  }
  find_next_event();
}

void MegaCd::Unit::reset_drive() {
  constexpr int kResetClocks = 1'250'000;
  play_disc(clock_);
  drive_.power_on();
  drive_clock_ = player_.has_value(); // which has its own
  drive_ready_ = clock_ + kResetClocks;
  drive_at_ = clock_ * kThirds + kBlockThirds;
  decoder_.reset();
  decoder_line_ = false;
  transfer_ended_ = transfer_ready_ = false;
  transfer_at_ = kNever;
  block_at_ = block_end_ = kNever;
}

void MegaCd::Unit::start_processor() {
  pending_ = 0;
  level_ = 0;
  waiting_ = false;
  late_count_ = 0;
  cpu_->setIPL(0);
  cpu_->reset();
}

void MegaCd::Unit::run_to(std::int64_t now) {
  if (now <= reached_) {
    return;
  }
  reached_ = now;
  const std::int64_t end = own_time(now);
  while (clock_ < end) {
    if (waiting_ && words_here()) {
      waiting_ = false;
      const std::size_t count = std::exchange(late_count_, 0);
      for (std::size_t index = 0; index < count; ++index) {
        write_words(late_[index].address, late_[index].value, late_[index].lanes);
      }
    }
    if (stopped() || waiting_) {
      skip_to(end);
      return;
    }
    if (stolen_ != 0) {
      cpu_->sync(std::exchange(stolen_, 0));
    }
    // An instruction that reads the word RAM while it is the console's is taken back, and tried again later.
    snapshot_ = !words_here();
    if (snapshot_) {
      cpu_->keep();
    }
    cpu_->execute_instruction();
    if (snapshot_ && waiting_ && late_count_ == 0) {
      cpu_->take_back();
      cpu_->setIPL(level_);
    }
  }
}

void MegaCd::Unit::skip_to(std::int64_t end) {
  while (clock_ < end) {
    clock_ = std::min(end, std::max(next_event_, clock_));
    if (clock_ >= next_event_) {
      run_events();
    }
  }
}

void MegaCd::Unit::advance(int cycles) {
  clock_ += cycles;
  if (clock_ >= next_event_) {
    run_events();
  }
}

void MegaCd::Unit::find_next_event() {
  const auto clocks = [](std::int64_t thirds) { return thirds == kNever ? kNever : (thirds + kThirds - 1) / kThirds; };
  next_event_ = least(timer_at_, rotation_at_, transfer_at_, clocks(drive_at_), clocks(block_at_), clocks(block_end_));
}

void MegaCd::Unit::run_events() {
  const std::int64_t thirds = clock_ * kThirds;
  while (timer_at_ <= clock_) {
    timer_at_ += kTimerClocks;
    if (timer_ == 0) {
      timer_ = timer_from_;
      raise(kTimer);
    } else {
      --timer_;
    }
  }
  while (rotation_at_ <= clock_) {
    if (split_ || !given_) {
      rotation_at_ = clock_ + Rotation::kStepClocks; // it waits for the memory as well
    } else if (rotation_.step(priority_)) {
      rotation_at_ = kNever;
      raise(kRotation);
    } else {
      rotation_at_ += Rotation::kStepClocks;
    }
  }
  if (drive_at_ <= thirds) {
    drive_at_ += kBlockThirds;
    play_disc(clock_);
    if (drive_clock_) {
      if (drive_.tick()) {
        raise(kDrive);
      }
      if (drive_.has_sector()) {
        decoder_.receive(drive_.sector());
      }
      if (drive_.has_subcode()) {
        take_subcode();
      }
    }
    if (player_) {
      player_->tick();
    }
  }
  if (block_end_ <= thirds) {
    const int ticks = decoder_.step_block();
    block_end_ = ticks != 0 ? block_end_ + std::int64_t{kBlockThirds} * ticks / Lc8951::kBlockTicks : kNever;
    check_decoder();
  }
  if (block_at_ <= thirds) {
    block_end_ = block_at_ + std::int64_t{kBlockThirds} * Lc8951::kInterruptTicks / Lc8951::kBlockTicks;
    block_at_ += kBlockThirds;
    decoder_.block();
    check_decoder();
  }
  while (transfer_at_ <= clock_) {
    step_transfer();
  }
  find_next_event();
}

// ---- the interrupts ----
// One that isn't enabled as it comes is lost.
void MegaCd::Unit::raise(int level) {
  const auto bit = static_cast<std::uint8_t>(1 << level);
  if ((enabled_ & bit) != 0) {
    pending_ = static_cast<std::uint8_t>(pending_ | bit);
    set_level();
  }
}

void MegaCd::Unit::set_level() {
  std::uint8_t level = 0;
  for (std::uint8_t each = kSubcode; each != 0 && level == 0; --each) {
    level = (pending_ >> each & 1) != 0 ? each : 0;
  }
  if (level != level_) {
    level_ = level;
    cpu_->setIPL(level);
  }
}

void MegaCd::Unit::acknowledge(int level) {
  pending_ = static_cast<std::uint8_t>(pending_ & ~(1 << level));
  set_level();
}

void MegaCd::Unit::check_decoder() {
  const bool line = decoder_.interrupt();
  if (line && !decoder_line_) {
    raise(kDecoder);
  }
  decoder_line_ = line;
}

// ---- the word RAM ----
// A word's place as the console sees it. Of its half, the last 128K are the same once more, with each character's
// lines together that on the screen are beside one another.
std::size_t MegaCd::Unit::console_word(std::uint32_t address) const {
  address &= 0x3FFFE;
  if (!split_) {
    return address >> 1;
  }
  if (address >= 0x20000) {
    const std::uint32_t inside = address & 0x1FFFF;
    // By their heights: 256 lines, 128, 64, and 32 twice
    const int shift = inside < 0x10000 ? 0 : inside < 0x18000 ? 1 : inside < 0x1C000 ? 2 : 3;
    const std::uint32_t kept = shift == 0 ? 0x10000U : shift == 1 ? 0x18000U : shift == 2 ? 0x1C000U : 0x1E000U;
    const std::uint32_t columns = 0xFC00U >> shift;
    const std::uint32_t lines = 0x3FCU >> shift & ~3U;
    address = (inside & kept) | (inside & columns) >> (8 - shift) | (inside & lines) << 6 | (inside & 2);
  }
  return half_index(address >> 1, true);
}

void MegaCd::Unit::wait_for_rotation(std::uint32_t address) {
  if (split_ || !rotation_.active()) {
    return;
  }
  constexpr int kAfter = 2;
  const int half = static_cast<int>(address >> 1 & 1);
  bool waited = false;
  while (rotation_.active() && rotation_.half() == half) {
    cpu_->sync(1);
    waited = true;
  }
  if (waited) {
    cpu_->sync(kAfter);
  }
}

std::uint16_t MegaCd::Unit::read_words(std::uint32_t address) {
  if (!split_) {
    return words_[address >> 1 & (Rotation::kWords - 1)];
  }
  if (address >= 0xC0000) {
    return words_[half_index(address >> 1, false)];
  }
  const std::uint16_t dots = words_[half_index(address >> 2, false)];
  const int pair = (address & 2) != 0 ? dots & 0xFF : dots >> 8;
  return static_cast<std::uint16_t>((pair & 0xF0) << 4 | (pair & 0x0F));
}

void MegaCd::Unit::write_words(std::uint32_t address, std::uint16_t value, int lanes) {
  if (!split_) {
    put_lanes(words_[address >> 1 & (Rotation::kWords - 1)], value, lanes);
  } else if (address >= 0xC0000) {
    put_lanes(words_[half_index(address >> 1, false)], value, lanes);
  } else {
    std::uint16_t& word = words_[half_index(address >> 2, false)];
    const int shift = (address & 2) != 0 ? 0 : 8;
    const int pair = (value >> 4 & 0xF0) | (value & 0x0F);
    const int mask = ((lanes & 2) != 0 ? 0xF0 : 0) | ((lanes & 1) != 0 ? 0x0F : 0);
    word = megadrive::put_dots(word, static_cast<std::uint16_t>(pair << shift),
                               static_cast<std::uint16_t>(mask << shift), priority_);
  }
}

// ---- the second processor's bus ----
std::uint16_t MegaCd::Unit::bus_read(std::uint32_t address, int lanes) {
  address &= 0xFFFFFE;
  if (address < 0x80000) {
    return program_[address >> 1];
  }
  if (address < 0xE0000) {
    if (!words_here()) {
      waiting_ = true;
      return 0;
    }
    wait_for_rotation(address);
    return read_words(address);
  }
  if (waiting_) {
    return 0;
  }
  constexpr int kUpper = 0x8000; // on the chips of 8 bits
  if (address < 0xFE0000) {
    if (!player_ || address < kPlayer || (lanes & 1) == 0) {
      return 0;
    }
    play_disc(clock_);
    return player_->read(address);
  }
  if (address < 0xFF0000) {
    return static_cast<std::uint16_t>(kUpper | backup_[address >> 1 & (kBackupBytes - 1)]);
  }
  if (address < 0xFF8000) {
    const int reg = static_cast<int>(address >> 1 & 0x1FFF);
    if (reg >= 0x1000) {
      return static_cast<std::uint16_t>(kUpper | samples_.read_memory(static_cast<std::uint32_t>(reg)));
    }
    samples_.run_to(clock_, synth_, frame_start_);
    return static_cast<std::uint16_t>(kUpper | samples_.read_address(reg));
  }
  return read_own_register(address & 0x7FFF, lanes);
}

void MegaCd::Unit::bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
  address &= 0xFFFFFE;
  if (address >= 0x80000 && address < 0xE0000) {
    if (!words_here()) {
      if (!waiting_ || late_count_ != 0) {
        waiting_ = true;
        if (late_count_ < late_.size()) {
          late_[late_count_++] = {address, value, static_cast<std::uint8_t>(lanes)};
        }
      }
      return;
    }
    wait_for_rotation(address);
    write_words(address, value, lanes);
    return;
  }
  if (waiting_ && late_count_ == 0) {
    return; // this instruction will be tried again
  }
  if (address < 0x80000) {
    if (address >> 9 >= protected_) {
      put_lanes(program_[address >> 1], value, lanes);
    }
    return;
  }
  if (address < 0xFE0000) {
    if (player_ && address >= kPlayer && (lanes & 1) != 0) {
      play_disc(clock_);
      player_->write(address, static_cast<std::uint8_t>(value));
    }
    return;
  }
  if (address >= 0xFF8000) {
    write_own_register(address & 0x7FFF, value, lanes);
  } else if ((lanes & 1) != 0) {
    const auto low = static_cast<std::uint8_t>(value);
    if (address < 0xFF0000) {
      backup_[address >> 1 & (kBackupBytes - 1)] = low;
    } else {
      write_samples(static_cast<int>(address >> 1 & 0x1FFF), low);
    }
  }
}

void MegaCd::Unit::write_samples(int address, std::uint8_t value) {
  samples_.run_to(clock_, synth_, frame_start_);
  if (address >= 0x1000) {
    samples_.write_memory(static_cast<std::uint32_t>(address), value);
  } else if (address < 0x10) {
    samples_.write(address, value);
  }
}

std::uint16_t MegaCd::Unit::peek(std::uint32_t address) const {
  address &= 0xFFFFFE;
  return address < 0x80000 ? program_[address >> 1] : address < 0xC0000 ? words_[address >> 1 & 0x1FFFF] : kNothing;
}

// ---- the registers of both sides ----
std::uint16_t MegaCd::Unit::memory_mode(bool console) const {
  const bool swapping = split_ ? swap_asked_ : given_;
  return static_cast<std::uint16_t>(protected_ << 8 | (console ? window_ << 6 : priority_ << 3) | (split_ ? 4 : 0) |
                                    (swapping ? 2 : 0) | (returned() ? 1 : 0));
}

std::uint16_t MegaCd::Unit::transfer_state() const {
  return static_cast<std::uint16_t>((transfer_ended_ ? 0x8000 : 0) | (transfer_ready_ ? 0x4000 : 0) |
                                    destination_ << 8);
}

std::uint16_t MegaCd::Unit::font_dots(std::uint32_t reg) const {
  const int bits = font_ >> (12 - static_cast<int>(reg - 0x50) * 2) & 15;
  int dots = 0;
  for (int bit = 3; bit >= 0; --bit) {
    dots = dots << 4 | ((bits >> bit & 1) != 0 ? font_colours_ >> 4 : font_colours_ & 15);
  }
  return static_cast<std::uint16_t>(dots);
}

std::uint16_t MegaCd::Unit::read_own_register(std::uint32_t reg, int /*lanes*/) {
  constexpr int kStopwatchMask = 0xFFF;
  if (reg >= 0x10 && reg < 0x20) {
    return commands_[reg >> 1 & 7];
  }
  if (reg >= 0x20 && reg < 0x30) {
    return answers_[reg >> 1 & 7];
  }
  if (reg >= 0x38 && reg < 0x42) {
    const std::size_t at = reg - 0x38;
    return static_cast<std::uint16_t>(drive_.status()[at] << 8 | drive_.status()[at + 1]);
  }
  if (reg >= 0x42 && reg < 0x4C) {
    const std::size_t at = reg - 0x42;
    return static_cast<std::uint16_t>(command_[at] << 8 | command_[at + 1]);
  }
  if (reg >= 0x50 && reg < 0x58) {
    return font_dots(reg);
  }
  if (reg >= 0x58 && reg < 0x68) {
    return rotation_.read(static_cast<int>(reg - 0x58) / 2);
  }
  if (reg >= 0x100 && reg < 0x200) {
    return subcode_[reg >> 1 & 63];
  }
  switch (reg) {
  case 0x00:
    return static_cast<std::uint16_t>(lights_ | (clock_ >= drive_ready_ ? 1 : 0));
  case 0x02:
    return memory_mode(false);
  case 0x04:
    return static_cast<std::uint16_t>(transfer_state() | decoder_register_);
  case 0x06: {
    const std::uint8_t value = decoder_register_ < 16 ? decoder_.read(decoder_register_) : 0xFF;
    decoder_register_ =
        decoder_register_ != 0 ? static_cast<std::uint8_t>((decoder_register_ + 1) & 31) : std::uint8_t{0};
    check_decoder();
    return value;
  }
  case 0x08: {
    if (destination_ == kToProcessor && transfer_ready_) {
      transfer_ready_ = false;
      if (decoder_.transferring()) {
        transfer_at_ = clock_ + 4;
        find_next_event();
      }
    }
    return transfer_word_;
  }
  case 0x0A:
    return static_cast<std::uint16_t>(transfer_address_ >> 3);
  case 0x0C:
    return static_cast<std::uint16_t>((clock_ - stopwatch_) / kTimerClocks & kStopwatchMask);
  case 0x0E:
    return static_cast<std::uint16_t>(flags_[0] << 8 | flags_[1]);
  case 0x30:
    return timer_from_;
  case 0x32:
    return enabled_;
  case 0x34:
    play_disc(clock_);
    return drive_.fading() ? 0x8000 : 0;
  case 0x36:
    return static_cast<std::uint16_t>((drive_.mute() ? 0x100 : 0) | (drive_clock_ ? 4 : 0));
  case 0x4C:
    return font_colours_;
  case 0x4E:
    return font_;
  case 0x68:
    return static_cast<std::uint16_t>(subcode_at_ << 1);
  default:
    return 0;
  }
}

void MegaCd::Unit::write_own_register(std::uint32_t reg, std::uint16_t value, int lanes) {
  const auto low = static_cast<std::uint8_t>(value);
  const bool lower = (lanes & 1) != 0;
  const bool upper = (lanes & 2) != 0;
  if (reg >= 0x20 && reg < 0x30) {
    put_lanes(answers_[reg >> 1 & 7], value, lanes);
    return;
  }
  if (reg >= 0x42 && reg < 0x4C) {
    const std::size_t at = reg - 0x42;
    if (upper) {
      command_[at] = value >> 8 & 15;
    }
    if (lower) {
      command_[at + 1] = value & 15;
      if (reg == 0x4A) {
        play_disc(clock_);
        drive_.command(command_);
      }
    }
    return;
  }
  if (reg >= 0x58 && reg < 0x68) {
    const bool active = rotation_.active();
    rotation_.write(static_cast<int>(reg - 0x58) / 2, value);
    if (rotation_.active() && !active) {
      rotation_at_ = clock_ + Rotation::kStepClocks;
      find_next_event();
    }
    return;
  }
  // Some of the registers have 8 bits, and take them from the lower half whichever byte is written.
  switch (reg) {
  case 0x00:
    if (upper) {
      lights_ = value & 0x0300;
    }
    if (lower && (value & 1) == 0) {
      reset_drive();
      find_next_event();
    }
    break;
  case 0x02: {
    const bool give_back = (value & 1) != 0;
    if (give_back) {
      given_ = false;
    }
    if (give_back != second_half_) {
      swap_asked_ = false;
    }
    second_half_ = give_back;
    split_ = (value & 4) != 0;
    priority_ = value >> 3 & 3;
    break;
  }
  case 0x04:
    if (lower) {
      decoder_register_ = value & 31;
    }
    if (upper) {
      destination_ = value >> 8 & 7;
      transfer_address_ = 0;
      transfer_ready_ = transfer_ended_ = false;
    }
    break;
  case 0x06:
    if (lower && decoder_register_ < 16) {
      const bool decoding = decoder_.decoding();
      decoder_.write(decoder_register_, low);
      if (decoder_.decoding() && !decoding) {
        // The first block's end is a little early: it began before.
        constexpr int kBegun = 350;
        block_at_ =
            clock_ * kThirds + std::int64_t{kBlockThirds} * (Lc8951::kBlockTicks - kBegun) / Lc8951::kBlockTicks;
      } else if (!decoder_.decoding()) {
        block_at_ = block_end_ = kNever;
      }
      if (decoder_.take_trigger()) {
        transfer_ready_ = transfer_ended_ = false;
        transfer_at_ = clock_ + 8;
      }
      if (!decoder_.transferring()) {
        transfer_at_ = kNever;
      }
      check_decoder();
      find_next_event();
    }
    decoder_register_ =
        decoder_register_ != 0 ? static_cast<std::uint8_t>((decoder_register_ + 1) & 31) : std::uint8_t{0};
    break;
  case 0x0A:
    transfer_address_ = static_cast<std::uint32_t>(value) << 3;
    break;
  case 0x0C:
    stopwatch_ = clock_;
    break;
  case 0x0E:
    flags_[1] = low;
    break;
  case 0x30:
    if (low == 0) {
      timer_at_ = kNever;
    } else if (timer_from_ == 0) {
      timer_at_ = clock_ + kTimerClocks;
    }
    timer_ = timer_from_ = low;
    find_next_event();
    break;
  case 0x32:
    if (lower) {
      enabled_ = low & 0x7E;
    }
    break;
  case 0x34:
    play_disc(clock_);
    put_lanes(fader_, value, lanes);
    drive_.set_fade(fader_ >> 4 & 0x7FF);
    break;
  case 0x36:
    if (lower) {
      const bool on = (value & 4) != 0;
      if (on && !drive_clock_) {
        raise(kDrive);
        drive_at_ = clock_ * kThirds + kBlockThirds;
        find_next_event();
      }
      drive_clock_ = on;
    }
    break;
  case 0x4C:
    font_colours_ = low;
    break;
  case 0x4E:
    put_lanes(font_, value, lanes);
    break;
  default:
    break;
  }
}

// ---- the disc ----
// Out of the decoder's buffer, a word or, for the sound chip, a byte.
void MegaCd::Unit::step_transfer() {
  constexpr int kWordClocks = 8;
  constexpr int kByteClocks = 19;
  constexpr int kStolen = 4;
  const bool to_register = destination_ == kToConsole || destination_ == kToProcessor;
  if (!decoder_.transferring() || (to_register && transfer_ready_)) {
    transfer_at_ = kNever; // it goes on when the word has been read
    return;
  }
  if ((destination_ == kToProgram && stopped()) || (destination_ == kToWords && !words_here())) {
    transfer_at_ = clock_ + kWordClocks;
    return;
  }
  const int count = decoder_.count();
  if (destination_ == kToSamples) {
    write_samples(0x1000 | static_cast<int>(transfer_address_ >> 1 & 0xFFF), decoder_.take_byte());
    transfer_address_ = (transfer_address_ + 2) & 0x7FFFF;
    decoder_.set_count(count - 1);
    transfer_at_ += kByteClocks;
    stolen_ += kStolen;
    if (count != 0) {
      return;
    }
  } else {
    const std::uint8_t high = decoder_.take_byte();
    transfer_word_ = static_cast<std::uint16_t>(high << 8 | decoder_.take_byte());
    transfer_at_ += kWordClocks;
    if (to_register) {
      transfer_ready_ = true;
      transfer_at_ = kNever;
    } else {
      if (destination_ == kToProgram) {
        program_[transfer_address_ >> 1] = transfer_word_;
        stolen_ += kStolen;
      } else if (destination_ == kToWords) {
        words_[split_ ? half_index(transfer_address_ >> 1, false) : transfer_address_ >> 1 & 0x1FFFF] = transfer_word_;
      }
      transfer_address_ = (transfer_address_ + 2) & 0x7FFFF;
    }
    // Whole words go, so that an odd count ends as the even one below it.
    decoder_.set_count(count - ((count & 1) != 0 ? 2 : 3));
    if (count > 2) {
      return;
    }
  }
  transfer_at_ = kNever;
  transfer_ended_ = true;
  decoder_.end_transfer();
  check_decoder();
}

void MegaCd::Unit::take_subcode() {
  subcode_at_ = (subcode_at_ + 49) & 63;
  const auto& symbols = drive_.subcode();
  for (std::size_t index = 0; index < symbols.size(); index += 2) {
    subcode_[(subcode_at_ + index / 2) % subcode_.size()] =
        static_cast<std::uint16_t>(symbols[index] << 8 | symbols[index + 1]);
  }
  raise(kSubcode);
}

void MegaCd::Unit::play_disc(std::int64_t end) {
  const auto time = [](std::int64_t count) {
    return count / kSampleGroup * kSampleGroupClocks + count % kSampleGroup * kSampleGroupClocks / kSampleGroup;
  };
  while (time(sample_count_) <= end) {
    if ((player_ ? player_->silent() : drive_.silent()) && heard_.left == 0 && heard_.right == 0) {
      while (time(sample_count_) <= end) {
        sample_count_ += std::max<std::int64_t>(1, (end - time(sample_count_)) / 300);
      }
      return;
    }
    constexpr int kWhole = 256;
    CdDrive::Sample next = player_ ? player_->sample() : drive_.sample();
    next.left = next.left * disc_gain_ / kWhole;
    next.right = next.right * disc_gain_ / kWhole;
    const std::int64_t at = std::max<std::int64_t>(0, console_time(time(sample_count_)) - frame_start_);
    synth_.add_delta(static_cast<std::uint32_t>(at), next.left - heard_.left, next.right - heard_.right);
    heard_ = next;
    ++sample_count_;
  }
}

void MegaCd::Unit::play_to(std::int64_t now) {
  const std::int64_t end = std::min(clock_, own_time(now));
  play_disc(end);
  samples_.run_to(end, synth_, frame_start_);
}

// ---- the console's side ----
// What only the console can change needs no catching up.
std::uint16_t MegaCd::Unit::read(std::uint32_t address, std::uint16_t open, std::int64_t now) {
  constexpr std::uint32_t kLineVector = 0x70;
  constexpr std::int64_t kSlack = 32; // of the console's cycles: what was given is found a little later
  if (address >= 0x200000) {
    run_to(now - kSlack);
    if (!split_ && given_) {
      return open;
    }
    copied_ = words_[console_word(address)];
    return copied_;
  }
  if ((address & 0x20000) != 0 && stopped()) {
    run_to(now - kSlack);
    return program_[window_ * kWindowWords + (address >> 1 & (kWindowWords - 1))];
  }
  address &= kBiosBytes - 2;
  if (address == kLineVector) {
    return kNothing;
  }
  return address == kLineVector + 2 ? line_vector_ : bios_[address >> 1];
}

void MegaCd::Unit::write(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now) {
  run_to(now);
  if (address >= 0x200000) {
    if (split_ || !given_) {
      put_lanes(words_[console_word(address)], value, lanes);
    }
  } else if ((address & 0x20000) != 0 && stopped()) {
    put_lanes(program_[window_ * kWindowWords + (address >> 1 & (kWindowWords - 1))], value, lanes);
  }
}

std::uint16_t MegaCd::Unit::read_register(std::uint32_t address, std::int64_t now) {
  run_to(now);
  const std::uint32_t reg = address & 0x3E;
  if (reg >= 0x10 && reg < 0x20) {
    return commands_[reg >> 1 & 7];
  }
  if (reg >= 0x20 && reg < 0x30) {
    return answers_[reg >> 1 & 7];
  }
  switch (reg) {
  case 0x00:
    return static_cast<std::uint16_t>(((enabled_ >> kConsole & 1) != 0 ? 0x8000 : 0) |
                                      ((pending_ >> kConsole & 1) != 0 ? 0x100 : 0) | (stopped() ? 2 : 0) |
                                      (released_ ? 1 : 0));
  case 0x02:
    return memory_mode(true);
  case 0x04:
    return transfer_state();
  case 0x06:
    return line_vector_;
  case 0x08:
    if (destination_ == kToConsole && transfer_ready_) {
      transfer_ready_ = false;
      if (decoder_.transferring()) {
        transfer_at_ = clock_ + 4;
        find_next_event();
      }
    }
    return transfer_word_;
  case 0x0C:
    return static_cast<std::uint16_t>((clock_ - stopwatch_) / kTimerClocks & 0xFFF);
  case 0x0E:
    return static_cast<std::uint16_t>(flags_[0] << 8 | flags_[1]);
  default:
    return kNothing;
  }
}

void MegaCd::Unit::write_register(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now) {
  run_to(now);
  const std::uint32_t reg = address & 0x3E;
  const bool lower = (lanes & 1) != 0;
  const bool upper = (lanes & 2) != 0;
  if (reg >= 0x10 && reg < 0x20) {
    put_lanes(commands_[reg >> 1 & 7], value, lanes);
    return;
  }
  switch (reg) {
  case 0x00:
    if (lower) {
      const bool release = (value & 1) != 0;
      // The console's sequence that resets the gate array: from here on a Mega-CD's program has the drive.
      if (player_ && !released_ && (value & 3) == 0 && protected_ == 0xFF && window_ == 0 && !split_ && given_) {
        reset_drive();
        player_->reset_drive();
        find_next_event();
      }
      held_ = (value & 2) != 0;
      if (release && !released_) {
        released_ = true;
        start_processor();
      } else if (!release) {
        released_ = false;
        pending_ = 0;
        set_level();
      }
    }
    if (upper && (value & 0x100) != 0) {
      raise(kConsole);
    }
    break;
  case 0x02:
    if (upper) {
      protected_ = static_cast<std::uint8_t>(value >> 8);
    }
    if (lower) {
      window_ = value >> 6 & 3;
      if ((value & 2) != 0) {
        given_ = true;
      } else {
        swap_asked_ = true;
      }
    }
    break;
  case 0x06:
    line_vector_ = value;
    break;
  case 0x0E:
    flags_[0] = static_cast<std::uint8_t>(value >> 8);
    break;
  default:
    break;
  }
}

void MegaCd::Unit::sync_state(emu::StateArchive& archive) {
  archive.section("mega_cd", 1, [&] {
    CpuArchive adapter{archive};
    cpu_->serialize(adapter);
    drive_.sync_state(archive);
    if (player_) {
      player_->sync_state(archive);
    }
    decoder_.sync_state(archive);
    rotation_.sync_state(archive);
    samples_.sync_state(archive);
    archive.sync_array("program", std::span(program_));
    archive.sync_array("words", std::span(words_));
    archive.sync_array("backup", std::span(backup_));
    archive.sync("copied", copied_);
    archive.sync("frame_start", frame_start_);
    archive.sync("clock", clock_);
    archive.sync("reached", reached_);
    archive.sync("stolen", stolen_);
    archive.sync("released", released_);
    archive.sync("held", held_);
    archive.sync("line_vector", line_vector_);
    archive.sync("window", window_);
    archive.sync("protected", protected_);
    archive.sync_array("flags", std::span(flags_));
    archive.sync_array("commands", std::span(commands_));
    archive.sync_array("answers", std::span(answers_));
    archive.sync("split", split_);
    archive.sync("given", given_);
    archive.sync("second_half", second_half_);
    archive.sync("swap_asked", swap_asked_);
    archive.sync("priority", priority_);
    archive.sync("waiting", waiting_);
    for (LateWrite& write : late_) {
      archive.sync("late_address", write.address);
      archive.sync("late_value", write.value);
      archive.sync("late_lanes", write.lanes);
    }
    archive.sync("late_count", late_count_);
    archive.sync("enabled", enabled_);
    archive.sync("pending", pending_);
    archive.sync("level", level_);
    archive.sync("decoder_line", decoder_line_);
    archive.sync("decoder_register", decoder_register_);
    archive.sync("destination", destination_);
    archive.sync("transfer_address", transfer_address_);
    archive.sync("transfer_word", transfer_word_);
    archive.sync("transfer_ended", transfer_ended_);
    archive.sync("transfer_ready", transfer_ready_);
    archive.sync("transfer_at", transfer_at_);
    archive.sync("stopwatch", stopwatch_);
    archive.sync("timer_at", timer_at_);
    archive.sync("timer", timer_);
    archive.sync("timer_from", timer_from_);
    archive.sync("rotation_at", rotation_at_);
    archive.sync("drive_at", drive_at_);
    archive.sync("block_at", block_at_);
    archive.sync("block_end", block_end_);
    archive.sync("drive_ready", drive_ready_);
    archive.sync("sample_count", sample_count_);
    archive.sync("heard_left", heard_.left);
    archive.sync("heard_right", heard_.right);
    archive.sync("drive_clock", drive_clock_);
    archive.sync_array("command", std::span(command_));
    archive.sync("fader", fader_);
    archive.sync_array("subcode", std::span(subcode_));
    archive.sync("subcode_at", subcode_at_);
    archive.sync("lights", lights_);
    archive.sync("font_colours", font_colours_);
    archive.sync("font", font_);
  });
  if (archive.is_reading()) {
    late_count_ = std::min(late_count_, late_.size());
    find_next_event();
  }
}

// ---- what the console sees of it ----
MegaCd::MegaCd(std::span<const std::uint8_t> bios, int crystal, devices::StereoSynth& synth, bool laser)
    : unit_(std::make_unique<Unit>(bios, crystal, synth, laser)) {}
MegaCd::~MegaCd() = default;

void MegaCd::power_on(std::int64_t now) { unit_->power_on(now, true); }
void MegaCd::reset(std::int64_t now) { unit_->power_on(now, false); }
void MegaCd::insert(const devices::optical::CdImage* disc, bool restored) {
  unit_->drive_.insert(disc, restored);
  if (unit_->player_) {
    unit_->player_->change_disc(nullptr, restored);
  }
}
void MegaCd::insert(const devices::optical::LaserSide* side, bool restored) {
  unit_->drive_.insert(side != nullptr ? &side->sectors() : nullptr, restored);
  if (unit_->player_) {
    unit_->player_->change_disc(side, restored);
  }
}
devices::optical::LaserPicture MegaCd::laser_picture() const {
  return unit_->player_ ? unit_->player_->picture() : devices::optical::LaserPicture{};
}
void MegaCd::set_levels(int disc, int samples) {
  unit_->disc_gain_ = disc;
  unit_->samples_.set_gain(samples);
}
void MegaCd::begin_frame(std::int64_t frame_start) {
  unit_->frame_start_ = frame_start;
  if (unit_->player_) {
    unit_->player_->begin_picture();
  }
}
void MegaCd::run_to(std::int64_t now) { unit_->run_to(now); }
void MegaCd::finish_sound(std::int64_t now) { unit_->play_to(now); }

std::uint16_t MegaCd::read(std::uint32_t address, std::uint16_t open, std::int64_t now) {
  return unit_->read(address, open, now);
}
void MegaCd::write(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now) {
  unit_->write(address, value, lanes, now);
}
std::uint16_t MegaCd::read_copying(std::uint32_t address, std::int64_t now) {
  constexpr std::uint32_t kWordRam = 0x200000;
  if (address < kWordRam) {
    return unit_->read(address, kNothing, now);
  }
  const std::uint16_t before = unit_->copied_;
  static_cast<void>(unit_->read(address, before, now));
  return before;
}
std::uint16_t MegaCd::read_register(std::uint32_t address, std::int64_t now) {
  return unit_->read_register(address, now);
}
void MegaCd::write_register(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now) {
  unit_->write_register(address, value, lanes, now);
}

std::span<std::uint16_t> MegaCd::program_ram() { return unit_->program_; }
std::span<std::uint16_t> MegaCd::word_ram() { return unit_->words_; }
std::span<std::uint8_t> MegaCd::sample_ram() { return unit_->samples_.memory(); }
std::span<const std::uint8_t> formatted_backup() {
  static const std::array<std::uint8_t, MegaCd::kBackupBytes> kFormatted = [] {
    std::array<std::uint8_t, MegaCd::kBackupBytes> bytes{};
    constexpr std::size_t kBlock = 0x40;
    constexpr std::uint8_t kFree = MegaCd::kBackupBytes / kBlock - 3; // the last block, and two that games keep free
    const auto put = [&](std::size_t from_end, std::string_view text) {
      std::ranges::copy(text, bytes.end() - static_cast<std::ptrdiff_t>(from_end));
    };
    put(kBlock, "___________");
    put(0x20, "SEGA_CD_ROM");
    put(0x10, "RAM_CARTRIDGE___");
    bytes[bytes.size() - 0x31] = kBlock;
    for (std::size_t copy = 0; copy < 4; ++copy) {
      bytes[bytes.size() - 0x2F + copy * 2] = kFree;
    }
    bytes[bytes.size() - 0x14] = 1;
    return bytes;
  }();
  return kFormatted;
}

std::span<std::uint8_t> MegaCd::backup_ram() { return unit_->backup_; }

std::uint16_t MegaCd::peek(std::uint32_t address) const {
  address &= 0x3FFFFE;
  if (address >= 0x200000) {
    return unit_->words_[address >> 1 & 0x1FFFF];
  }
  return unit_->bios_[address >> 1 & (kBiosBytes / 2 - 1)];
}

void MegaCd::sync_state(emu::StateArchive& archive) { unit_->sync_state(archive); }

} // namespace megadrive
} // namespace vitrine::cores
