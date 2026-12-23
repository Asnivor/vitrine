// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru src/towns/towns.cpp, townsio.cpp, memory/physmem.cpp and memory/memaccess.cpp (the maps)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/board.h"

#include <algorithm>
#include <climits>
#include <utility>

namespace vitrine::cores::fmtowns {
namespace {

constexpr int kSoundHz = 8'000'000;
constexpr std::int64_t kSoundTicks = kTicksPerSecond / kSoundHz;
constexpr std::int64_t kTimerHz = 307'200;
constexpr std::int64_t kCrystalHz = 32'768;
// The serial port's 16 times 9,600 baud: what its timer is set to doesn't matter with nothing plugged in.
constexpr std::int64_t kSerialHz = 153'600;
// The DMA controller's transfer: four clocks at 8 MHz.
constexpr std::int64_t kDmaTransfer = kMicrosecond / 2;
// A frame is a field, unless the CRTC is set to something that no monitor would show.
constexpr std::int64_t kShortestFrame = kTicksPerSecond / 125;
constexpr std::int64_t kLongestFrame = kTicksPerSecond / 20;

constexpr int kSpriteNs = 75'000;

// The interrupts: the slave's are from 8.
constexpr int kTimerLine = 0;
constexpr int kKeyboardLine = 1;
constexpr int kSerialLine = 2;
constexpr int kFloppyLine = 6;
constexpr int kSlaveLine = 7;
constexpr int kScsiLine = 8;
constexpr int kCdLine = 9;
constexpr int kVerticalLine = 11;
constexpr int kSoundLine = 13;

constexpr int kFloppyChannel = 0;
constexpr int kScsiChannel = 1;
constexpr int kCdChannel = 3;

// The 80386DX's map.
constexpr std::uint32_t kVideoMemory = 0x80000000;
constexpr std::uint32_t kPackedVideo = 0x80100000;
constexpr std::uint32_t kSpriteMemory = 0x81000000;
constexpr std::uint32_t kMartyRom = 0x90000000; // Vitrine's own place for the console's extra ROMs
constexpr std::uint32_t kDosRom = 0xC2000000;
constexpr std::uint32_t kDictionaryRom = 0xC2080000;
constexpr std::uint32_t kFontRom = 0xC2100000;
constexpr std::uint32_t kCmos = 0xC2140000;
constexpr std::uint32_t kFont20Rom = 0xC2180000;
constexpr std::uint32_t kWaveMemory = 0xC2200000;
constexpr std::uint32_t kSystemRom = 0xFFFC0000;
constexpr std::uint32_t kUnmapped = 0xE0000000;

// The first generation's memory, and the later machines' in their compatible mode (port 5ECh writes both as 6).
constexpr std::uint8_t kSlowWait = 6;

// The mixer: ymfm's and the RF5C68's 16-bit samples, and the CD's, to the synth's in 256ths.
constexpr int kFmGain = 128;
constexpr int kPcmGain = 128;
constexpr int kCdGain = 128;
constexpr int kBeeperVolume = 20;

// Fujitsu's electronic volume: 64 steps of half a decibel, and two switches.
int volume_gain(std::uint8_t level, std::uint8_t control) {
  if ((control & 0x04) == 0) {
    return 0;
  }
  if ((control & 0x08) != 0) {
    return 65'536;
  }
  std::int64_t gain = 65'536;
  for (int step = level & 63; step < 63; ++step) {
    gain = gain * 61'870 / 65'536;
  }
  return static_cast<int>((control & 0x10) != 0 ? gain * 1'646 / 65'536 : gain);
}

} // namespace

Board::Board(const Options& options, RomSet roms, emu::ControllerDefinition& controller)
    : options_(options), roms_(std::move(roms)), small_map_(options.model.processor == Processor::I80386Sx),
      ram_(options.ram_bytes), keyboard_(controller), gamepads_(controller, options.port1, options.port2),
      video_(kSpriteNs), cd_(options.model.cd_sectors_per_second),
      disks_({options.model.floppy_drives, options.model.drives_1440, !options.model.marty}, cd_) {
  // As a dumped one: Fujitsu's mark, the machine's ID and a serial number. It is read from its last byte.
  serial_rom_.fill(0xFF);
  constexpr std::array<std::uint8_t, 8> kMark{0x04, 0x65, 0x54, 0xA4, 0x95, 0x45, 0x35, 0x5F};
  std::ranges::copy(kMark, serial_rom_.begin());
  serial_rom_[0x17] = static_cast<std::uint8_t>(options.model.machine_id >> 8);
  serial_rom_[0x18] = static_cast<std::uint8_t>(options.model.machine_id & 0xFF);
  constexpr std::array<std::uint8_t, 7> kSerial{0x10, 0x32, 0x54, 0x6E, 0x10, 0x00, 0x00};
  std::ranges::copy(kSerial, serial_rom_.begin() + 0x19);
  synth_.set_rates(kSoundHz, 48'000);
  beeper_.set_volume(kBeeperVolume);
  clock_.start(options.clock_start);
  update_gains();
}

void Board::power_on() {
  std::ranges::fill(ram_, std::uint8_t{0});
  reset_reason_ = 0;
  reset();
}

void Board::reset() {
  planes_mapped_ = true;
  boot_rom_mapped_ = true;
  nmi_mask_ = 0;
  dictionary_mapped_ = false;
  ank_font_mapped_ = false;
  text_written_ = false;
  dictionary_bank_ = 0;
  kanji_row_ = 0;
  const bool slow = options_.model.wait_5e0 || options_.compatible;
  ram_wait_ = slow ? kSlowWait : 0;
  video_wait_ = slow ? kSlowWait : 0;
  serial_rom_control_ = 0;
  serial_rom_bit_ = 0;
  timer_control_ = 0;
  timer0_out_ = false;
  timer1_out_ = false;
  buzzer_ = false;
  vertical_interrupt_ = false;
  serial_enable_ = 0;
  mute_ = 3;
  audio_ = 0;
  pcm_mask_ = 0;
  pcm_flags_ = 0;
  catch_up_timer();
  catch_up_sound();
  timer_.reset();
  timer2_.reset();
  for (int channel = 0; channel < 3; ++channel) {
    timer_.gate(channel, true);
    timer2_.gate(channel, true);
  }
  for (devices::Upd71071& controller : dma_) {
    controller.reset();
  }
  master_.reset();
  slave_.reset();
  serial_.reset();
  fm_.reset();
  pcm_.reset();
  video_.reset();
  disks_.reset(now_);
  cd_.reset();
  scsi_.reset();
  keyboard_.reset();
  gamepads_.reset();
  update_beeper();
  update_requests();
  update_interrupt();
  remap();
  schedule();
}

void Board::shut_down() {
  reset_reason_ |= 2;
  processor_reset_ = true;
}

// ---- time ----

void Board::begin_frame(const emu::InputFrame& input) {
  polled_ = false;
  frame_over_ = false;
  frame_start_ = now_;
  keyboard_.update(input, now_);
  gamepads_.update(input);
  schedule();
}

emu::AudioView Board::end_frame() {
  catch_up_sound();
  clock_.run_to(clocks_at(now_, kCrystalHz));
  const std::int64_t sound = now_ / kSoundTicks;
  emu::AudioView view;
  view.samples = synth_.end_frame(static_cast<std::uint32_t>(sound - sound_start_));
  sound_start_ = sound;
  schedule();
  return view;
}

bool Board::take_polled() { return std::exchange(polled_, false); }
bool Board::take_processor_reset() { return std::exchange(processor_reset_, false); }

void Board::run_events() {
  const std::int64_t target = now_;
  while (next_event_ <= target) {
    now_ = next_event_;
    if (video_.next_event() <= now_) {
      video_.run_to(now_);
      if (video_.take_vertical_sync()) {
        vertical_interrupt_ = true;
      }
    }
    if (timer_event_ <= now_) {
      catch_up_timer();
    }
    if (sound_event_ <= now_) {
      catch_up_sound();
    }
    if (disks_.next_event() <= now_) {
      disks_.run_to(now_);
    }
    if (cd_.next_event() <= now_) {
      catch_up_sound(); // the disc's music stops for a read
      cd_.run_to(now_);
    }
    if (scsi_.next_event() <= now_) {
      scsi_.run_to(now_);
    }
    if (keyboard_.next_event() <= now_) {
      keyboard_.run_to(now_);
    }
    run_dma();
    const std::int64_t elapsed = now_ - frame_start_;
    if ((video_.fields() != field_ && elapsed >= kShortestFrame) || elapsed >= kLongestFrame) {
      field_ = video_.fields();
      frame_over_ = true;
      frame_start_ = now_;
    }
    schedule();
  }
  now_ = target;
  update_requests();
}

void Board::schedule() {
  int clocks = INT_MAX;
  // The timers' outputs matter by themselves only when something listens to them.
  if ((timer_control_ & 1) != 0) {
    clocks = std::min(clocks, timer_.clocks_to_change(0));
  }
  if ((timer_control_ & 2) != 0) {
    clocks = std::min(clocks, timer_.clocks_to_change(1));
  }
  if ((timer_control_ & 4) != 0 || buzzer_) {
    clocks = std::min(clocks, timer_.clocks_to_change(2));
  }
  timer_event_ = clocks == INT_MAX ? INT64_MAX : time_of_clock(timer_clock_ + clocks, kTimerHz);
  std::int64_t sound = fm_.next_event();
  if (pcm_mask_ != 0) {
    sound = std::min(sound, pcm_.next_event());
  }
  sound_event_ = sound == INT64_MAX ? INT64_MAX : sound * kSoundTicks;
  next_event_ = std::min({video_.next_event(), timer_event_, sound_event_, disks_.next_event(), cd_.next_event(),
                          scsi_.next_event(), keyboard_.next_event(), frame_start_ + kLongestFrame});
}

void Board::catch_up_timer() {
  const std::int64_t target = clocks_at(now_, kTimerHz);
  while (timer_clock_ < target) {
    std::int64_t clocks = target - timer_clock_;
    const bool heard = (timer_control_ & 4) != 0 || buzzer_;
    if (heard) {
      clocks = std::min<std::int64_t>(clocks, std::max(1, timer_.clocks_to_change(2)));
    }
    clocks = std::min<std::int64_t>(clocks, INT_MAX);
    for (int channel = 0; channel < 3; ++channel) {
      const bool before = timer_.output(channel);
      const int falls = timer_.clock(channel, static_cast<int>(clocks));
      const int rises = falls + (timer_.output(channel) ? 1 : 0) - (before ? 1 : 0);
      if (rises > 0 && channel == 0) {
        timer0_out_ = true;
      } else if (rises > 0 && channel == 1) {
        timer1_out_ = true;
      }
      timer2_.clock(channel, static_cast<int>(clocks) * (channel == 1 ? 4 : 1));
    }
    timer_clock_ += clocks;
    if (heard) {
      const std::int64_t clock = time_of_clock(timer_clock_, kTimerHz) / kSoundTicks - sound_start_;
      beeper_.set_level(synth_, static_cast<std::uint32_t>(std::max<std::int64_t>(clock, 0)), timer_.output(2));
    }
  }
}

void Board::update_beeper() {
  const bool heard = (timer_control_ & 4) != 0 || buzzer_;
  const std::int64_t clock = std::max<std::int64_t>(now_ / kSoundTicks - sound_start_, 0);
  beeper_.set_level(synth_, static_cast<std::uint32_t>(clock), heard && timer_.output(2));
}

void Board::catch_up_sound() {
  const std::int64_t clock = now_ / kSoundTicks;
  fm_.run_to(clock, synth_, sound_start_);
  pcm_.run_to(clock, synth_, sound_start_);
  cd_.play_to(now_, synth_, sound_start_, kSoundTicks, cd_left_, cd_right_);
  // A bank's flag is only kept while its interrupt is allowed.
  pcm_flags_ |= static_cast<std::uint8_t>(pcm_.take_banks_left() & pcm_mask_);
}

void Board::update_gains() {
  const bool on = (audio_ & 0x40) != 0;
  fm_.set_gain(on && (mute_ & 2) != 0 ? kFmGain : 0);
  pcm_.set_gain(on && (mute_ & 1) != 0 ? kPcmGain : 0);
  const Volume& volume = volume_[1];
  cd_left_ = on ? volume_gain(volume.level[0], volume.control[0]) * kCdGain / 65'536 : 0;
  cd_right_ = on ? volume_gain(volume.level[1], volume.control[1]) * kCdGain / 65'536 : 0;
}

// ---- interrupts and DMA ----

void Board::update_requests() {
  master_.set_request(kTimerLine,
                      (timer0_out_ && (timer_control_ & 1) != 0) || (timer1_out_ && (timer_control_ & 2) != 0));
  master_.set_request(kKeyboardLine, keyboard_.interrupt());
  master_.set_request(kSerialLine, (serial_enable_ & 1) != 0 && serial_.transmit_ready());
  master_.set_request(kFloppyLine, disks_.interrupt());
  slave_.set_request(kScsiLine - 8, scsi_.interrupt());
  slave_.set_request(kCdLine - 8, cd_.interrupt());
  slave_.set_request(kVerticalLine - 8, vertical_interrupt_);
  slave_.set_request(kSoundLine - 8, fm_.interrupt() || pcm_flags_ != 0);
  update_interrupt();
}

void Board::update_interrupt() {
  master_.set_request(kSlaveLine, slave_.interrupt());
  const bool level = master_.interrupt();
  if (level != interrupt_level_) {
    interrupt_level_ = level;
    processor_->set_interrupt(level);
  }
}

std::uint8_t Board::acknowledge_interrupt() {
  std::uint8_t vector = 0xFF;
  for (int pulse = 0; pulse < 2; ++pulse) {
    vector = master_.inta();
    if (master_.cascade() == kSlaveLine) {
      vector = slave_.inta();
    }
  }
  update_interrupt();
  return vector;
}

void Board::run_dma() {
  using Direction = devices::Upd71071::Direction;
  devices::Upd71071& controller = dma_[0];
  std::int64_t transfers = 0;
  while (disks_.data_request()) {
    const auto transfer = controller.take(kFloppyChannel);
    if (!transfer) {
      break;
    }
    if (transfer->direction == Direction::FromMemory) {
      disks_.dma_write(read8(transfer->address));
    } else {
      const std::uint8_t value = disks_.dma_read();
      if (transfer->direction == Direction::ToMemory) {
        write8(transfer->address, value);
      }
    }
    ++transfers;
  }
  while (scsi_.data_request()) {
    const auto transfer = controller.take(kScsiChannel);
    if (!transfer) {
      break;
    }
    HardDiskImage* disk = disks_.hard_disk();
    for (int i = 0; i < transfer->bytes && scsi_.data_request(); ++i) {
      const std::uint32_t address = transfer->address + static_cast<std::uint32_t>(i);
      if (transfer->direction == Direction::FromMemory) {
        scsi_.dma_write(read8(address), now_, disk);
      } else {
        const std::uint8_t value = scsi_.dma_read(now_, disk);
        if (transfer->direction == Direction::ToMemory) {
          write8(address, value);
        }
      }
    }
    disks_.note_hard_disk_use(now_);
    ++transfers;
  }
  if (cd_.sector_waiting() && controller.enabled(kCdChannel)) {
    // The drive's buffer goes across in one run.
    const std::span<const std::uint8_t> sector = cd_.sector();
    std::size_t position = 0;
    while (position < sector.size()) {
      const auto transfer = controller.take(kCdChannel);
      if (!transfer) {
        break;
      }
      for (int i = 0; i < transfer->bytes && position < sector.size(); ++i, ++position) {
        if (transfer->direction == Direction::ToMemory) {
          dma_byte(*transfer, i, sector[position]);
        }
      }
      ++transfers;
      if (transfer->last) {
        break;
      }
    }
    cd_.sector_taken(now_);
  }
  if (transfers > 0) {
    processor_->stall(transfers * kDmaTransfer);
  }
}

// ---- memory ----

std::uint32_t Board::canonical_high(std::uint32_t address) const {
  switch (address >> 19) {
  case 0x600000 >> 19: return options_.model.marty ? kDosRom | (address & 0x7FFFF) : address;
  case 0x680000 >> 19:
  case 0x700000 >> 19:
  case 0x780000 >> 19:
  case 0x800000 >> 19: return options_.model.marty ? kMartyRom + (address - 0x680000) : address;
  case 0xA00000 >> 19:
  case 0xA80000 >> 19: return kVideoMemory | (address & 0x7FFFF);
  case 0xB00000 >> 19:
  case 0xB80000 >> 19: return kPackedVideo | (address & 0x7FFFF);
  case 0xC00000 >> 19: return kSpriteMemory | (address & 0x7FFFF);
  case 0xE00000 >> 19: return options_.model.marty ? kUnmapped : kDosRom | (address & 0x7FFFF);
  case 0xE80000 >> 19: return kDictionaryRom | (address & 0x7FFFF);
  case 0xF00000 >> 19: return kFontRom | (address & 0x7FFFF);
  case 0xF80000 >> 19: return address >= 0xFC0000 ? 0xFF000000 | address : kWaveMemory | (address & 0x7FFFF);
  default: return address >= 0xA00000 ? kUnmapped : address;
  }
}

const std::uint8_t* Board::rom_at(std::uint32_t address) const {
  const auto within = [&](const std::vector<std::uint8_t>& rom, std::uint32_t base) -> const std::uint8_t* {
    return address >= base && address - base < rom.size() ? rom.data() + (address - base) : nullptr;
  };
  if (address >= kSystemRom) {
    return roms_.system.data() + (address - kSystemRom);
  }
  for (const auto& [rom, base] : {std::pair{&roms_.dos, kDosRom}, std::pair{&roms_.dictionary, kDictionaryRom},
                                  std::pair{&roms_.font, kFontRom}, std::pair{&roms_.font20, kFont20Rom},
                                  std::pair{&roms_.marty, kMartyRom}}) {
    if (const std::uint8_t* found = within(*rom, base)) {
      return found;
    }
  }
  return nullptr;
}

// What lies under a megabyte, or null for what isn't plain memory.
const std::uint8_t* Board::low_memory(std::uint32_t address) const {
  if (address >= 0xF8000) {
    return boot_rom_mapped_ ? roms_.system.data() + 0x38000 + (address - 0xF8000) : ram_.data() + address;
  }
  if (!planes_mapped_ || address < 0xC0000 || address >= 0xDA000) {
    return ram_.data() + address;
  }
  if (address >= 0xD0000) {
    if (!dictionary_mapped_) {
      return ram_.data() + address;
    }
    return address < 0xD8000 ? roms_.dictionary.data() + ((dictionary_bank_ * 0x8000U + (address & 0x7FFF)) & 0x7FFFF)
                             : cmos_.data() + (address - 0xD8000);
  }
  if (address >= 0xC8000 && address < 0xCC000 && ank_font_mapped_ && address >= 0xCA000) {
    // The 8 by 8 characters, then the 8 by 16 ones.
    return address < 0xCB000 ? roms_.font.data() + 0x3D000 + (address & 0x7FF)
                             : roms_.font.data() + 0x3D800 + (address & 0xFFF);
  }
  return address >= 0xCB000 && address < 0xCF000 ? ram_.data() + address : nullptr;
}

const std::uint8_t* Board::read_page(std::uint32_t address) {
  address = canonical(address) & ~0xFFFU;
  if (address < ram_.size()) {
    if (address >= 0x100000) {
      return ram_.data() + address;
    }
    // The 8 by 8 characters repeat in their page.
    return address == 0xCA000 && ank_font_mapped_ && planes_mapped_ ? nullptr : low_memory(address);
  }
  if (address >= kVideoMemory && address < kVideoMemory + Video::kMemoryBytes) {
    return video_.memory().data() + (address - kVideoMemory);
  }
  if (address >= kSpriteMemory && address < kSpriteMemory + Sprites::kMemoryBytes) {
    return video_.sprite_memory().data() + (address - kSpriteMemory);
  }
  return rom_at(address);
}

std::uint8_t* Board::write_page(std::uint32_t address) {
  address = canonical(address) & ~0xFFFU;
  if (address < ram_.size()) {
    const bool plain = address < 0xC0000 || address >= 0x100000 ||
                       (address >= 0xF8000 ? !boot_rom_mapped_
                                           : !planes_mapped_ || address >= 0xDA000 ||
                                                 (address >= 0xCC000 && address < 0xCF000) ||
                                                 (address >= 0xD0000 && !dictionary_mapped_));
    return plain ? ram_.data() + address : nullptr;
  }
  if (video_writes_direct_ && address >= kVideoMemory && address < kVideoMemory + Video::kMemoryBytes) {
    return video_.memory().data() + (address - kVideoMemory);
  }
  if (address >= kSpriteMemory && address < kSpriteMemory + Sprites::kMemoryBytes) {
    return video_.sprite_memory().data() + (address - kSpriteMemory);
  }
  return nullptr;
}

int Board::wait_states(std::uint32_t address) const {
  address = canonical(address);
  if (address < ram_.size()) {
    return planes_mapped_ && address >= 0xC0000 && address < 0xD0000 ? video_wait_ : ram_wait_;
  }
  return address >= kVideoMemory && address < kMartyRom ? video_wait_ : ram_wait_;
}

std::uint8_t Board::read_window(std::uint32_t address) {
  if (address < 0xC8000) {
    return video_.read_plane(address - 0xC0000);
  }
  if (address < 0xCB000) {
    return video_.sprite_memory()[address - 0xC8000];
  }
  if (address >= 0xCFF80 && address < 0xCFFC0) {
    return read_compatible_port(static_cast<int>(address - 0xCFF80));
  }
  return ram_[address];
}

void Board::write_window(std::uint32_t address, std::uint8_t value) {
  if (address < 0xC8000) {
    video_.write_plane(address - 0xC0000, value);
  } else if (address < 0xCB000) {
    text_written_ = true;
    video_.sprite_memory()[address - 0xC8000] = value;
  } else if (address >= 0xCFF80 && address < 0xCFFC0) {
    write_compatible_port(static_cast<int>(address - 0xCFF80), value);
  } else if (address < 0xD0000) {
    ram_[address] = value;
  } else if (address >= 0xD8000 && address < 0xDA000) {
    cmos_[address - 0xD8000] = value; // the only other place that isn't a page is the dictionary's ROM
  }
}

std::uint8_t Board::read_physical(std::uint32_t address) {
  if (address < ram_.size()) {
    if (address >= 0x100000) {
      return ram_[address];
    }
    const std::uint8_t* memory = low_memory(address);
    return memory != nullptr ? *memory : read_window(address);
  }
  if (address >= kVideoMemory && address < kVideoMemory + Video::kMemoryBytes) {
    return video_.memory()[address - kVideoMemory];
  }
  if (address >= kPackedVideo && address < kPackedVideo + Video::kMemoryBytes) {
    return video_.memory()[Video::interleaved(address - kPackedVideo)];
  }
  if (address >= kSpriteMemory && address < kSpriteMemory + Sprites::kMemoryBytes) {
    return video_.sprite_memory()[address - kSpriteMemory];
  }
  if (address >= kCmos && address < kCmos + kCmosBytes) {
    return cmos_[address - kCmos];
  }
  if (address >= kWaveMemory && address < kWaveMemory + 0x1000) {
    return pcm_.read_memory(address - kWaveMemory);
  }
  const std::uint8_t* rom = rom_at(address);
  return rom != nullptr ? *rom : 0xFF;
}

void Board::write_physical(std::uint32_t address, std::uint8_t value) {
  if (address < ram_.size()) {
    if (write_page(address) != nullptr) {
      ram_[address] = value;
    } else if (address < 0xF8000) {
      write_window(address, value);
    }
  } else if (address >= kVideoMemory && address < kVideoMemory + Video::kMemoryBytes) {
    video_.write_masked(address - kVideoMemory, value);
  } else if (address >= kPackedVideo && address < kPackedVideo + Video::kMemoryBytes) {
    video_.write_masked(Video::interleaved(address - kPackedVideo), value);
  } else if (address >= kSpriteMemory && address < kSpriteMemory + Sprites::kMemoryBytes) {
    video_.sprite_memory()[address - kSpriteMemory] = value;
  } else if (address >= kCmos && address < kCmos + kCmosBytes) {
    cmos_[address - kCmos] = value;
  } else if (address >= kWaveMemory && address < kWaveMemory + 0x1000) {
    catch_up_sound();
    pcm_.write_memory(address - kWaveMemory, value);
  }
}

std::uint8_t Board::peek(std::uint32_t address) const {
  address = canonical(address);
  if (address >= 0xCFF80 && address < 0xD0000 && planes_mapped_) {
    return 0xFF; // registers
  }
  // Nothing else here has an effect of being read.
  return const_cast<Board*>(this)->read_physical(address);
}

void Board::poke(std::uint32_t address, std::uint8_t value) {
  address = canonical(address);
  if (address < ram_.size() && write_page(address) != nullptr) {
    ram_[address] = value;
  }
}

void Board::remap() {
  video_writes_direct_ = true;
  const std::uint8_t selected = video_.read_mask_address();
  for (std::uint8_t pair = 0; pair < 2; ++pair) {
    video_.write_mask_address(pair);
    video_writes_direct_ = video_writes_direct_ && video_.read_mask(0) == 0xFF && video_.read_mask(1) == 0xFF;
  }
  video_.write_mask_address(selected);
  if (processor_ != nullptr) {
    processor_->refresh_pages();
  }
}

// ---- the FM-R's registers, in memory at CFF80h and as ports from FF80h ----

const std::uint8_t* Board::kanji_pattern() const {
  const int high = kanji_high_;
  const int low = kanji_low_;
  int code = 0;
  if (high < 0x28) {
    static constexpr std::array<int, 4> kBlocks{0, 2, 1, 3};
    code = kBlocks[static_cast<std::size_t>((low - 0x20) >> 5 & 3)] * 0x100 + (high & 7) * 0x20 + (low & 31);
  } else {
    code = 0x400 + (((high - 0x30) >> 4) * 3 + ((low - 0x20) >> 5 & 3)) * 0x200 + (high & 15) * 0x20 + (low & 31);
  }
  return roms_.font.data() + static_cast<std::size_t>(code & 0x1FFF) * 32 + static_cast<std::size_t>(kanji_row_) * 2;
}

std::uint8_t Board::read_compatible_port(int reg) {
  switch (reg) {
  case 0x01: return video_.read_plane_mask();
  case 0x04: return 0;
  case 0x06: {
    const int value = 0x10 | (video_.vertical_sync() ? 0x04 : 0) | (video_.horizontal_sync(now_) ? 0x80 : 0);
    return static_cast<std::uint8_t>(value);
  }
  case 0x14: return 0x80;
  case 0x16: return kanji_pattern()[0];
  case 0x17: {
    const std::uint8_t value = kanji_pattern()[1];
    kanji_row_ = (kanji_row_ + 1) & 15;
    return value;
  }
  case 0x18:
    catch_up_timer();
    buzzer_ = true;
    update_beeper();
    return 0xFF;
  default: return 0xFF;
  }
}

void Board::write_compatible_port(int reg, std::uint8_t value) {
  switch (reg) {
  case 0x01: video_.write_plane_mask(value); break;
  case 0x02: video_.write_plane_display(value, now_); break;
  case 0x03: video_.write_plane_page(value); break;
  case 0x14: kanji_high_ = value & 0x7F; break;
  case 0x15:
    kanji_low_ = value;
    kanji_row_ = 0;
    break;
  case 0x18:
    catch_up_timer();
    buzzer_ = false;
    update_beeper();
    break;
  case 0x19:
    ank_font_mapped_ = (value & 1) != 0;
    remap();
    break;
  default: break;
  }
}

// ---- ports ----

std::uint8_t Board::in8(int port) {
  const std::uint8_t value = read_port(port);
  if (port_log) {
    port_log(port, value, false);
  }
  update_requests();
  schedule();
  return value;
}

std::uint16_t Board::in16(int port) {
  if (port == 0x442) {
    return video_.read_crtc(now_);
  }
  const std::uint8_t low = in8(port);
  return static_cast<std::uint16_t>(low | in8(port + 1) << 8);
}

void Board::out8(int port, std::uint8_t value) {
  if (port_log) {
    port_log(port, value, true);
  }
  write_port(port, value);
  run_dma(); // a channel may have been let go
  update_requests();
  schedule();
}

void Board::out16(int port, std::uint16_t value) {
  if (port == 0x442) {
    if (port_log) {
      port_log(port, value, true);
    }
    video_.write_crtc(value, 0xFFFF, now_);
    schedule();
    return;
  }
  out8(port, static_cast<std::uint8_t>(value));
  out8(port + 1, static_cast<std::uint8_t>(value >> 8));
}

std::uint8_t Board::read_port(int port) {
  if (port >= 0x3000 && port < 0x3000 + 2 * static_cast<int>(kCmosBytes)) {
    return (port & 1) == 0 ? cmos_[static_cast<std::size_t>(port - 0x3000) / 2] : 0xFF;
  }
  if (port >= 0xFF80 && port < 0xFFC0) {
    return read_compatible_port(port - 0xFF80);
  }
  if (port >= 0xA0 && port < 0xC0) {
    return dma_[static_cast<std::size_t>(port >> 4 & 1)].read(port & 15);
  }
  if (port >= 0x4D5 && port < 0x500) {
    return read_sound_port(port);
  }
  switch (port) {
  case 0x00:
  case 0x02: return master_.read(port >> 1 & 1);
  case 0x10:
  case 0x12: return slave_.read(port >> 1 & 1);
  case 0x20: {
    const std::uint8_t reason = reset_reason_;
    reset_reason_ &= 0xFC;
    return reason;
  }
  case 0x22: return 0;
  case 0x26: return static_cast<std::uint8_t>(now_ / kMicrosecond);
  case 0x27: return static_cast<std::uint8_t>(now_ / kMicrosecond >> 8);
  case 0x28: return nmi_mask_;
  case 0x30: return static_cast<std::uint8_t>(options_.model.machine_id);
  case 0x31: return static_cast<std::uint8_t>(options_.model.machine_id >> 8);
  case 0x32: return read_serial_rom();
  case 0x40:
  case 0x42:
  case 0x44:
    catch_up_timer();
    if (port == 0x42) {
      timer1_out_ = false;
    }
    return timer_.read(port >> 1 & 3);
  case 0x50:
  case 0x52:
  case 0x54:
    catch_up_timer();
    return timer2_.read(port >> 1 & 3);
  case 0x60:
    catch_up_timer();
    return static_cast<std::uint8_t>((timer0_out_ ? 1 : 0) | (timer1_out_ ? 2 : 0) | (timer_control_ & 3) << 2 |
                                     ((timer_control_ & 4) != 0 ? 0x10 : 0));
  case 0x6C: processor_->stall(kMicrosecond); return 0xFF;
  case 0x70:
    clock_.run_to(clocks_at(now_, kCrystalHz));
    return static_cast<std::uint8_t>((clock_.busy() ? 0 : 0x80) | 0x70 | clock_.read());
  case 0x200:
  case 0x202:
  case 0x204:
  case 0x206:
  case 0x208:
  case 0x20D:
  case 0x20E: return disks_.read(port, now_);
  case 0x400: return 0xFE;
  case 0x404: return planes_mapped_ ? 0 : 0x80;
  case 0x442: return static_cast<std::uint8_t>(video_.read_crtc(now_));
  case 0x443: return static_cast<std::uint8_t>(video_.read_crtc(now_) >> 8);
  case 0x44A: return video_.read_output();
  case 0x44C: return video_.read_status();
  case 0x450: return video_.sprites().read_address();
  case 0x452: return video_.sprites().read_data();
  case 0x45A:
  case 0x45B: return video_.read_mask(port & 1);
  case 0x470: return 0x80; // no high-resolution CRTC
  case 0x471: return 0;
  case 0x480: return static_cast<std::uint8_t>((boot_rom_mapped_ ? 0 : 2) | (dictionary_mapped_ ? 1 : 0));
  case 0x484: return dictionary_bank_;
  case 0x48A: return 6; // no card
  case 0x490: return card_bank_;
  case 0x491: return static_cast<std::uint8_t>(0x80 | card_attribute_);
  case 0x4C0:
  case 0x4C2:
  case 0x4C4: return cd_.read(port, now_);
  case 0x4D0:
  case 0x4D2: polled_ = true; return gamepads_.read((port - 0x4D0) / 2, now_);
  case 0x5C0: return 0xFF;
  case 0x5C8: return std::exchange(text_written_, false) ? 0xFF : 0;
  case 0x5E0: return options_.model.wait_5e0 ? ram_wait_ : 0xFF;
  case 0x5E2: return ram_wait_;
  case 0x5E6: return video_wait_;
  case 0x5E8: return static_cast<std::uint8_t>(ram_.size() >> 20);
  case 0x5EC: return !options_.model.fast_mode ? 0xFF : ram_wait_ == 0 && video_wait_ < 3 ? 1 : 0;
  case 0x600:
  case 0x602:
  case 0x604: polled_ = true; return keyboard_.read(port, now_);
  case 0xA00: return serial_.read_data();
  case 0xA02:
    serial_.run_to(clocks_at(now_, kSerialHz));
    return serial_.status();
  case 0xA06: return static_cast<std::uint8_t>(0xF8 | ((serial_enable_ & 1) != 0 && serial_.transmit_ready() ? 1 : 0));
  case 0xC30:
  case 0xC32: {
    if (options_.model.marty) {
      return 0xFF;
    }
    return scsi_.read(port, now_, disks_.hard_disk());
  }
  case 0xFD90: return video_.read_palette_code();
  case 0xFD92:
  case 0xFD94:
  case 0xFD96: return video_.read_palette((port - 0xFD92) == 0 ? 0 : (port - 0xFD92) == 2 ? 2 : 1);
  case 0xFDA0:
    return static_cast<std::uint8_t>((video_.vertical_sync() ? 1 : 0) | (video_.horizontal_sync(now_) ? 2 : 0));
  default:
    if (port >= 0xFD98 && port < 0xFDA0) {
      return video_.read_digital_palette(port & 7);
    }
    return 0xFF;
  }
}

void Board::write_port(int port, std::uint8_t value) {
  if (port >= 0x3000 && port < 0x3000 + 2 * static_cast<int>(kCmosBytes)) {
    if ((port & 1) == 0) {
      cmos_[static_cast<std::size_t>(port - 0x3000) / 2] = value;
    }
    return;
  }
  if (port >= 0xFF80 && port < 0xFFC0) {
    write_compatible_port(port - 0xFF80, value);
    return;
  }
  if (port >= 0xA0 && port < 0xC0) {
    dma_[static_cast<std::size_t>(port >> 4 & 1)].write(port & 15, value);
    return;
  }
  if (port >= 0x4D5 && port < 0x500 && port != 0x4D6) {
    write_sound_port(port, value);
    return;
  }
  switch (port) {
  case 0x00:
  case 0x02: master_.write(port >> 1 & 1, value); break;
  case 0x10:
  case 0x12: slave_.write(port >> 1 & 1, value); break;
  case 0x28: nmi_mask_ = value & 1; break;
  case 0x20:
    if ((value & 1) != 0) {
      reset_reason_ |= 1;
      processor_reset_ = true;
    }
    break;
  case 0x32: write_serial_rom(value); break;
  case 0x40:
  case 0x42:
  case 0x44:
  case 0x46:
    catch_up_timer();
    timer_.write(port >> 1 & 3, value);
    if (port == 0x42) {
      timer1_out_ = false;
    }
    break;
  case 0x50:
  case 0x52:
  case 0x54:
  case 0x56:
    catch_up_timer();
    timer2_.write(port >> 1 & 3, value);
    break;
  case 0x60:
    catch_up_timer();
    timer_control_ = value & 7;
    if ((value & 0x80) != 0) {
      timer0_out_ = false;
    }
    update_beeper();
    break;
  case 0x6C: processor_->stall(kMicrosecond); break;
  case 0x70: clock_data_ = value & 15; break;
  case 0x80:
    clock_.run_to(clocks_at(now_, kCrystalHz));
    if ((value & 0x80) != 0) {
      if ((value & 1) != 0) {
        clock_.write_address(clock_data_);
      }
      if ((value & 2) != 0) {
        clock_.write(clock_data_);
      }
    }
    clock_control_ = value;
    break;
  case 0x200:
  case 0x202:
  case 0x204:
  case 0x206:
  case 0x208:
  case 0x20C: disks_.write(port, value, now_); break;
  case 0x404:
    planes_mapped_ = (value & 0x80) == 0;
    remap();
    break;
  case 0x440: video_.write_crtc_address(value); break;
  case 0x442: video_.write_crtc(value, 0x00FF, now_); break;
  case 0x443: video_.write_crtc(static_cast<std::uint16_t>(value << 8), 0xFF00, now_); break;
  case 0x448: video_.write_output_address(value); break;
  case 0x44A: video_.write_output(value, now_); break;
  case 0x450: video_.sprites().write_address(value); break;
  case 0x452: video_.sprites().write_data(value); break;
  case 0x458: video_.write_mask_address(value); break;
  case 0x45A:
  case 0x45B:
    if (video_.read_mask(port & 1) != value) {
      video_.write_mask(port & 1, value);
      const bool direct = video_writes_direct_;
      if (direct || value == 0xFF) {
        remap();
      }
    }
    break;
  case 0x480:
    boot_rom_mapped_ = (value & 2) == 0;
    dictionary_mapped_ = (value & 1) != 0;
    remap();
    break;
  case 0x484:
    dictionary_bank_ = value & 15;
    remap();
    break;
  case 0x490: card_bank_ = value & 0x3F; break;
  case 0x491: card_attribute_ = value & 1; break;
  case 0x4C0:
  case 0x4C2:
  case 0x4C4:
  case 0x4C6:
    catch_up_sound();
    cd_.write(port, value, now_);
    break;
  case 0x4D6: gamepads_.write(value); break;
  case 0x5CA: vertical_interrupt_ = false; break;
  case 0x5E0:
    if (options_.model.wait_5e0) {
      ram_wait_ = value & 7;
      remap();
    }
    break;
  case 0x5E2:
    if (!options_.model.wait_5e0) {
      ram_wait_ = value & 7;
      remap();
    }
    break;
  case 0x5E6:
    if (!options_.model.wait_5e0) {
      video_wait_ = value & 7;
      remap();
    }
    break;
  case 0x5EC:
    if (options_.model.fast_mode) {
      ram_wait_ = (value & 1) != 0 ? 0 : kSlowWait;
      video_wait_ = ram_wait_;
      remap();
    }
    break;
  case 0x600:
  case 0x602:
  case 0x604: keyboard_.write(port, value, now_); break;
  case 0xA00: serial_.write_data(value); break;
  case 0xA02: serial_.write_control(value); break;
  case 0xA08: serial_enable_ = value; break;
  case 0xC30:
  case 0xC32:
    if (!options_.model.marty) {
      scsi_.write(port, value, now_, disks_.hard_disk());
    }
    break;
  case 0xFD90: video_.write_palette_code(value); break;
  case 0xFD92: video_.write_palette(0, value, now_); break;
  case 0xFD94: video_.write_palette(2, value, now_); break;
  case 0xFD96: video_.write_palette(1, value, now_); break;
  case 0xFDA0: video_.write_layers_shown(value, now_); break;
  default:
    if (port >= 0xFD98 && port < 0xFDA0) {
      video_.write_digital_palette(port & 7, value);
    }
    break;
  }
}

std::uint8_t Board::read_sound_port(int port) {
  if (port >= 0x4E0 && port < 0x4E4) {
    return read_volume(port);
  }
  switch (port) {
  case 0x4D5: return mute_;
  case 0x4D8:
  case 0x4DC: catch_up_sound(); return fm_.status();
  // The microphone: silence, always ready. Shadow of the Beast II waits for a value above the lowest.
  case 0x4E7: return 0x01;
  case 0x4E8: return 0x01;
  case 0x4E9: catch_up_sound(); return static_cast<std::uint8_t>((fm_.interrupt() ? 1 : 0) | (pcm_flags_ != 0 ? 8 : 0));
  case 0x4EA: return pcm_mask_;
  case 0x4EB: catch_up_sound(); return std::exchange(pcm_flags_, std::uint8_t{0});
  case 0x4EC: return audio_;
  default: return 0xFF;
  }
}

void Board::write_sound_port(int port, std::uint8_t value) {
  catch_up_sound();
  if (port >= 0x4E0 && port < 0x4E4) {
    write_volume(port, value);
    return;
  }
  if (port >= 0x4F0 && port <= 0x4F8) {
    pcm_.write(port & 15, value);
    return;
  }
  switch (port) {
  case 0x4D5:
    mute_ = value & 3;
    update_gains();
    break;
  case 0x4D8: fm_.write_address(0, value); break;
  case 0x4DA: fm_.write_data(0, value); break;
  case 0x4DC: fm_.write_address(1, value); break;
  case 0x4DE: fm_.write_data(1, value); break;
  case 0x4EA:
    pcm_mask_ = value;
    pcm_flags_ &= value;
    break;
  case 0x4EC:
    audio_ = value;
    update_gains();
    break;
  default: break;
  }
}

// Two chips of four channels: the line in and microphone's (4E0h, 4E1h), and the CD's (4E2h, 4E3h).
void Board::write_volume(int port, std::uint8_t value) {
  Volume& volume = volume_[static_cast<std::size_t>(port >> 1 & 1)];
  if ((port & 1) != 0) {
    volume.selected = value & 3;
    volume.control[volume.selected] = value & 0x1C;
  } else {
    volume.level[volume.selected] = value & 0x3F;
  }
  update_gains();
}

std::uint8_t Board::read_volume(int port) const {
  const Volume& volume = volume_[static_cast<std::size_t>(port >> 1 & 1)];
  return (port & 1) != 0 ? static_cast<std::uint8_t>(volume.selected | volume.control[volume.selected])
                         : volume.level[volume.selected];
}

// A serial PROM of 256 bits: bit 7 resets its counter as it falls, bit 6 is its clock, and bit 5 selects it when low.
std::uint8_t Board::read_serial_rom() const {
  const std::uint8_t byte = serial_rom_[31U - (serial_rom_bit_ >> 3)];
  return static_cast<std::uint8_t>((serial_rom_control_ & 0xC0) | (byte >> (serial_rom_bit_ & 7) & 1));
}

void Board::write_serial_rom(std::uint8_t value) {
  if ((value & 0x20) == 0) {
    if ((serial_rom_control_ & 0x80) != 0 && (value & 0x80) == 0) {
      serial_rom_bit_ = 0;
    } else if ((value & 0x80) == 0 && (serial_rom_control_ & 0x40) == 0 && (value & 0x40) != 0) {
      ++serial_rom_bit_;
    }
  }
  serial_rom_control_ = value;
}

// ---- the state ----

void Board::sync_state(emu::StateArchive& archive) {
  archive.section("board", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("cmos", std::span(cmos_));
    archive.sync("now", now_);
    archive.sync("frame_start", frame_start_);
    archive.sync("sound_start", sound_start_);
    archive.sync("timer_clock", timer_clock_);
    archive.sync("field", field_);
    archive.sync("frame_over", frame_over_);
    archive.sync("processor_reset", processor_reset_);
    archive.sync("interrupt_level", interrupt_level_);
    archive.sync("planes_mapped", planes_mapped_);
    archive.sync("boot_rom_mapped", boot_rom_mapped_);
    archive.sync("nmi_mask", nmi_mask_);
    archive.sync("dictionary_mapped", dictionary_mapped_);
    archive.sync("ank_font_mapped", ank_font_mapped_);
    archive.sync("text_written", text_written_);
    archive.sync("dictionary_bank", dictionary_bank_);
    archive.sync("kanji_high", kanji_high_);
    archive.sync("kanji_low", kanji_low_);
    archive.sync("kanji_row", kanji_row_);
    archive.sync("ram_wait", ram_wait_);
    archive.sync("video_wait", video_wait_);
    archive.sync("reset_reason", reset_reason_);
    archive.sync("serial_rom_control", serial_rom_control_);
    archive.sync("serial_rom_bit", serial_rom_bit_);
    archive.sync("timer_control", timer_control_);
    archive.sync("timer0_out", timer0_out_);
    archive.sync("timer1_out", timer1_out_);
    archive.sync("buzzer", buzzer_);
    archive.sync("clock_control", clock_control_);
    archive.sync("clock_data", clock_data_);
    archive.sync("vertical_interrupt", vertical_interrupt_);
    archive.sync("serial_enable", serial_enable_);
    archive.sync("card_bank", card_bank_);
    archive.sync("card_attribute", card_attribute_);
    archive.sync("mute", mute_);
    archive.sync("audio", audio_);
    archive.sync("pcm_mask", pcm_mask_);
    archive.sync("pcm_flags", pcm_flags_);
    for (Volume& volume : volume_) {
      archive.sync("selected", volume.selected);
      archive.sync_array("level", std::span(volume.level));
      archive.sync_array("control", std::span(volume.control));
    }
    keyboard_.sync_state(archive);
    gamepads_.sync_state(archive);
    video_.sync_state(archive);
    cd_.sync_state(archive);
    disks_.sync_state(archive);
    scsi_.sync_state(archive);
    master_.sync_state(archive);
    slave_.sync_state(archive);
    timer_.sync_state(archive);
    timer2_.sync_state(archive);
    dma_[0].sync_state(archive);
    dma_[1].sync_state(archive);
    clock_.sync_state(archive);
    serial_.sync_state(archive);
    fm_.sync_state(archive);
    pcm_.sync_state(archive);
    beeper_.sync_state(archive);
    synth_.sync_state(archive);
  });
  if (archive.is_reading()) {
    update_gains();
    remap();
    schedule();
  }
}

} // namespace vitrine::cores::fmtowns
