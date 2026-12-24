// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/at_board.h"

#include <algorithm>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::uint32_t kConventionalEnd = 0xA0000;
constexpr std::uint32_t kVideoEnd = 0xC0000;
constexpr std::uint32_t kMonochromeMemory = 0xB0000;
constexpr std::uint32_t kColorMemory = 0xB8000;
constexpr std::uint32_t kRomStart = 0xC0000;
constexpr std::uint32_t kExtendedStart = 0x100000;
constexpr std::uint32_t kRomBytes = kExtendedStart - kRomStart;
constexpr std::uint32_t kHighRom = 0xFE0000; // the BIOS again, at the top of the sixteenth megabyte
constexpr std::uint32_t kA20 = 0x100000;
constexpr std::uint8_t kOpenBus = 0xFF;
constexpr std::size_t kNowhere = ~std::size_t{0};

// The BIOS's key buffer pointers (0040:001A), which everything that asks it for a key reads.
constexpr std::uint32_t kKeyBufferPointers = 0x41A;

constexpr std::int64_t kSlowStep = 50 * kMicrosecond;
constexpr std::int64_t kColorLine = 912 * kDotTicks;
constexpr std::int64_t kMonochromeLine = 882 * kMonochromeDotTicks;

// A slot's cycle: 6 clocks of the bus for a card of 8 bits and 3 for one of 16, at 8 MHz or the processor's own clock
// if that is slower. The processor's own cycle is two clocks of it.
constexpr int kNarrowCycle = 6;
constexpr int kWideCycle = 3;
constexpr int kOwnCycle = 2;
// What a refresh takes, in clocks of the bus.
constexpr int kRefreshCycle = 5;
// The DMA controllers run at half the bus's clock.
constexpr int kDmaClock = 2;
constexpr int kMostDmaClocks = 1000;

constexpr int kSoundHz = 3'579'545; // three times the timer's
constexpr std::int64_t kSoundPerTimer = 3;
constexpr int kSpeakerLevel = 9000;

// Interrupt requests: the second controller's are 8 and up.
enum Request {
  kTimer = 0,
  kKeyboard = 1,
  kSecond = 2,
  kSerial2 = 3,
  kSerial = 4,
  kPrinter2 = 5,
  kDiskette = 6,
  kPrinter = 7
};
enum SecondRequest {
  kClock = 0,
  kVertical = 1,
  kFree10 = 2,
  kFree11 = 3,
  kMouse = 4,
  kCoprocessor = 5,
  kFixedDisk = 6,
  kDisc = 7
};
constexpr int kDisketteChannel = 2;
constexpr int kFirstWideChannel = 4;

// Port 61h.
constexpr int kSpeakerGate = 0x01;
constexpr int kSpeakerData = 0x02;

// Port 92h, from IBM's PS/2 on and in most chip sets for the 80386 and 80486: quicker than the keyboard controller.
constexpr int kSystemPort = 0x92;
constexpr int kFastReset = 0x01;
constexpr int kFastA20 = 0x02;

// Where the 386's BIOS looks for its chip set's registers, by the number that it writes to the port before.
constexpr int kChipSetData = 0x23;
constexpr int kChipSetIndex = 0x22;
// The 386's BIOS opens line A20 for its block moves through this register of the chip set, whose make isn't known.
constexpr std::uint8_t kChipSetA20Register = 0x87;
constexpr int kChipSetA20 = 0x02;
// Award's BIOS was made for VIA's VT82C486A, which has its registers here. The one read below says what is shadow
// memory.
constexpr int kViaData = 0xA9;
constexpr int kViaIndex = 0xA8;
constexpr std::uint8_t kViaShadowRegister = 0x32;

// CMOS registers beyond the clock's own.
enum Cmos : std::size_t {
  kDisketteTypes = 0x10,
  kAmiStart = 0x11,
  kFixedDiskTypes = 0x12,
  kEquipment = 0x14,
  kBaseLow = 0x15,
  kExtendedLow = 0x17,
  kFixedDiskType = 0x19,
  kUserDisk = 0x1B, // the shape of the clones' type 47, for the first drive and the second
  kUserDisk2 = 0x24,
  kAmiOptions = 0x2D,
  kChecksum = 0x2E,
  kExtendedFound = 0x30,
  kCentury = 0x32,
  kAmiSettings = 0x34, // what the later AMI BIOSes keep
  kAmiCoprocessor = 0x35,
  kAmiColors = 0x37, // of its setup program
  kAmiChecksum = 0x3E,
};
constexpr int kUserType = 47;

// Award's BIOS clears a type 47 and has two of its own for what it finds or its user types, each with one place for the
// shape: the cylinders, the heads, the write precompensation, the landing zone and the sectors.
struct AwardDrive {
  int type;
  std::size_t place;
};
constexpr std::array<AwardDrive, 2> kAwardDrives{{{0x31, 0x26}, {0x30, 0x1E}}};

// IBM's BIOS has the shapes of the drives it knows at F000:E401, sixteen bytes for each type from 1 on.
constexpr std::size_t kDriveTable = 0xFE401 - kRomStart;
constexpr int kDriveTypes = 47;

int diskette_type(Disks::DriveType type) {
  switch (type) {
  case Disks::DriveType::k360K:
    return 1;
  case Disks::DriveType::k1200K:
    return 2;
  case Disks::DriveType::k720K:
    return 3;
  case Disks::DriveType::k1440K:
    return 4;
  default:
    return 0;
  }
}

Disks::Config disks_config(const AtConfig& config) {
  Disks::Config result;
  result.drives = config.drives;
  result.hard_disks = config.hard_disks;
  result.cdrom = config.cdrom;
  result.at = true;
  return result;
}

devices::EgaVga::Config graphics_config(AtVideo video) {
  constexpr std::int64_t k25 = kTicksPerSecond / 25'175'000;
  constexpr std::int64_t k28 = 890; // 28.322 MHz
  constexpr std::int64_t kUnused = k25;
  devices::EgaVga::Config result;
  switch (video) {
  case AtVideo::kEga:
    result.kind = devices::EgaVga::Kind::kEga;
    result.dot_ticks = {kDotTicks, kMonochromeDotTicks, kDotTicks, kDotTicks,
                        kDotTicks, kDotTicks,           kDotTicks, kDotTicks};
    break;
  case AtVideo::kEt4000:
    // The crystals of Tseng's own boards.
    result.kind = devices::EgaVga::Kind::kEt4000;
    result.memory = 0x100000;
    result.dot_ticks = {k25, k28, 775, 700, 630, 561, 445, 388};
    break;
  default:
    result.dot_ticks = {k25, k28, kUnused, kUnused, k25, k28, kUnused, kUnused};
    break;
  }
  return result;
}

} // namespace

AtBoard::AtBoard(const AtConfig& config, RomSet roms, emu::ControllerDefinition& controller)
    : config_(config), ram_(config.base_bytes + config.extended_bytes), rom_(kRomBytes, kOpenBus),
      keys_(controller, config.model == Model::kAt5170 ? KeyboardKind::kAt84 : KeyboardKind::kEnhanced101),
      game_port_(controller, config.joysticks), disks_(disks_config(config)),
      fixed_disk_(config.ide ? devices::AtFixedDisk::Kind::kIde : devices::AtFixedDisk::Kind::kWd1003),
      controller_(config.ps2_mouse ? devices::I8042::Kind::kPs2 : devices::I8042::Kind::kAt),
      cards_(config.sound, synth_) {
  if (config.cdrom) {
    disc_drive_.emplace();
  }
  controller_.replace_keyboard(config.model == Model::kAt5170 ? devices::AtKeyboard::Model::kAt
                                                              : devices::AtKeyboard::Model::kEnhanced);
  if (config.mouse) {
    serial_.plug_mouse(controller);
  } else if (config.ps2_mouse) {
    constexpr int kMost = 127;
    pointer_ = Pointer{};
    pointer_->left = controller.add_button("Mouse Left", "Mouse");
    pointer_->right = controller.add_button("Mouse Right", "Mouse");
    pointer_->axis_x = controller.add_axis("Mouse X", {-kMost, kMost, 0}, "Mouse");
    pointer_->axis_y = controller.add_axis("Mouse Y", {-kMost, kMost, 0}, "Mouse");
  }
  if (config.coprocessor) {
    x87_.emplace(config.model == Model::kAt5170 || config.model == Model::kAt286 ? devices::X87Model::k80287
                 : config.model == Model::kAt486                                 ? devices::X87Model::k80486
                                                                                 : devices::X87Model::k80387);
  }
  if (monochrome()) {
    monochrome_.emplace(config.video == AtVideo::kHercules, roms.characters);
  } else if (config.video == AtVideo::kCga || config.video == AtVideo::kCgaComposite) {
    color_.emplace(config.video == AtVideo::kCga ? Cga::Output::kRgb : Cga::Output::kCompositeNew, roms.characters);
  } else {
    graphics_.emplace(graphics_config(config.video));
  }
  for (const RomImage& image : roms.images) {
    std::copy(image.bytes.begin(), image.bytes.end(),
              rom_.begin() + static_cast<std::ptrdiff_t>(image.address - kRomStart));
    for (std::size_t at = 0; at < image.bytes.size(); at += std::size_t{1} << kPageBits) {
      rom_pages_[(image.address - kRomStart + at) >> kPageBits] = true;
    }
  }
  const std::int64_t slot_ticks = std::max(kProcessor8, config.processor_ticks);
  const auto waits = [&](int cycle) {
    const std::int64_t ticks = cycle * slot_ticks - kOwnCycle * config.processor_ticks;
    return static_cast<int>((ticks + config.processor_ticks - 1) / config.processor_ticks);
  };
  narrow_waits_ = waits(kNarrowCycle);
  wide_waits_ = waits(kWideCycle);
  synth_.set_rates(kSoundHz, emu::kAudioSampleRate);

  // A clock that has been set, with the settings the setup program would have made.
  clock_.set_address(0x0A);
  clock_.write(0x26);
  clock_.set_address(0x0B);
  clock_.write(0x02);
  clock_.set_time(config.clock_year % 100, 1, 1, 1, 0, 0, 0);
  reset(0, true);
}

// ---- reset and settings ----

// The type of a disk: the largest of its shape that fits on it, or else the 20 MB drive that the AT came with.
int AtBoard::known_type(devices::DiskShape shape) const {
  constexpr std::size_t kEntry = 16;
  constexpr std::size_t kHeads = 2;
  constexpr std::size_t kSectors = 14;
  int best = 2;
  int most = 0;
  for (int type = 1; type < kDriveTypes; ++type) {
    const std::uint8_t* entry = &rom_[kDriveTable + static_cast<std::size_t>(type - 1) * kEntry];
    const int cylinders = entry[0] | entry[1] << 8;
    if (entry[kHeads] == shape.heads && entry[kSectors] == shape.sectors && cylinders <= shape.cylinders &&
        cylinders > most) {
      best = type;
      most = cylinders;
    }
  }
  return best;
}

void AtBoard::reset(std::int64_t time, bool cold) {
  now_ = time;
  timer_time_ = time;
  sound_start_ = time - (timer_ticks_ + 1) * kTimerTicks;
  cards_.reset();
  cards_.begin_frame(sound_start_);
  timer_event_ = time;
  video_event_ = time;
  slow_time_ = time;
  stall_ = 0;
  if (cold) {
    std::ranges::fill(ram_, std::uint8_t{0});
    if (graphics_) {
      graphics_->clear_memory();
    } else {
      std::ranges::fill(video_memory(), std::uint8_t{0});
    }
    controller_.keyboard().power_on();
    if (pointer_) {
      pointer_->mouse.power_on();
    }
  }
  controller_.reset();
  keys_.reset();
  // A colour display unless it says otherwise, no lock, and all the board's memory.
  controller_.set_input_port(static_cast<std::uint8_t>(0xB0 | (monochrome() ? 0x40 : 0)));
  dma_.reset();
  wide_dma_.reset();
  timer_.reset();
  timer_.gate(0, true);
  timer_.gate(1, true);
  timer_.gate(2, false);
  pic_.reset();
  slave_pic_.reset();
  serial_.reset(time);
  parallel_.reset();
  if (x87_) {
    x87_->initialize();
  }
  if (graphics_) {
    graphics_->reset(time);
  } else if (color_) {
    color_->reset();
  } else {
    monochrome_->reset();
  }
  disks_.reset(time);
  fixed_disk_.reset();
  attach_fixed_disks();
  if (disc_drive_) {
    disc_drive_->reset();
  }
  pages_.fill(0);
  port_b_ = 0;
  cmos_address_ = 0;
  refresh_ = false;
  system_port_ = 0;
  chip_set_index_ = 0;
  chip_set_a20_ = 0;
  reset_requested_ = false;
  a20_ = controller_.a20();
  map_changed_ = true;
  coprocessor_failed_ = false;
  update_speaker();
  write_configuration();
  update_requests();
  schedule();
}

void AtBoard::put_cmos(std::size_t index, int value) {
  if (index >= devices::Mc146818::kRamSize + 14) {
    high_cmos_[index - devices::Mc146818::kRamSize - 14] = static_cast<std::uint8_t>(value);
    return;
  }
  auto kept = clock_.ram();
  kept[index - 14] = static_cast<std::uint8_t>(value);
  clock_.set_ram(kept);
}

// What the setup program would have found out: the machine as it is put together. The rest is the user's.
void AtBoard::write_configuration() {
  put_cmos(0x0E, 0); // the battery and the settings are good
  put_cmos(0x0F, 0);
  put_cmos(kDisketteTypes, diskette_type(config_.drives[0]) << 4 | diskette_type(config_.drives[1]));
  const int drives = disks_.floppy_drives();
  const int display = monochrome() ? 0x30 : graphics_ ? 0x00 : 0x20;
  put_cmos(kEquipment, (drives > 0 ? (drives - 1) << 6 | 1 : 0) | display | (x87_ ? 0x02 : 0));
  put_cmos(kBaseLow, static_cast<int>(config_.base_bytes >> 10 & 0xFF));
  put_cmos(kBaseLow + 1, static_cast<int>(config_.base_bytes >> 18));
  // With 16 MB the last of it is behind the BIOS's second place, where no program can reach it.
  const std::uint32_t extended = std::min(config_.extended_bytes, kHighRom - kExtendedStart);
  for (const std::size_t place : {std::size_t{kExtendedLow}, std::size_t{kExtendedFound}}) {
    put_cmos(place, static_cast<int>(extended >> 10 & 0xFF));
    put_cmos(place + 1, static_cast<int>(extended >> 18));
  }
  put_cmos(kCentury, 0x19);

  int types = 0;
  for (std::size_t drive = 0; drive < 2; ++drive) {
    const devices::DiskImage* disk = static_cast<int>(drive) < config_.hard_disks ? disks_.hard_disk(drive) : nullptr;
    int type = 0;
    if (disk != nullptr) {
      const devices::DiskShape shape = disk->shape();
      type = config_.award ? kAwardDrives[drive].type : config_.ide ? kUserType : known_type(shape);
      if (config_.award) {
        const std::size_t place = kAwardDrives[drive].place;
        const int cylinders = std::min(shape.cylinders, 1024);
        put_cmos(place, cylinders & 0xFF);
        put_cmos(place + 1, cylinders >> 8);
        put_cmos(place + 2, shape.heads);
        put_cmos(place + 3, 0xFF); // no write precompensation
        put_cmos(place + 4, 0xFF);
        put_cmos(place + 5, (cylinders - 1) & 0xFF);
        put_cmos(place + 6, (cylinders - 1) >> 8);
        put_cmos(place + 7, shape.sectors);
      } else if (config_.ide) {
        const std::size_t place = drive == 0 ? kUserDisk : kUserDisk2;
        const int cylinders = std::min(shape.cylinders, 1024);
        put_cmos(place, cylinders & 0xFF);
        put_cmos(place + 1, cylinders >> 8);
        put_cmos(place + 2, shape.heads);
        put_cmos(place + 3, 0xFF); // no write precompensation
        put_cmos(place + 4, 0xFF);
        put_cmos(place + 5, shape.heads > 8 ? 0x08 : 0);
        put_cmos(place + 6, cylinders & 0xFF);
        put_cmos(place + 7, cylinders >> 8);
        put_cmos(place + 8, shape.sectors);
      }
    }
    put_cmos(kFixedDiskType + drive, type > 15 ? type : 0);
    types |= std::min(type, 15) << (drive == 0 ? 4 : 0);
  }
  put_cmos(kFixedDiskTypes, types);

  const bool ami = config_.model == Model::kAt386 || (config_.model == Model::kAt486 && !config_.award);
  if (ami && clock_.ram()[kAmiColors - 14] == 0) {
    // Never set up. By the BIOS's own table of its options: the memory test ticks, the way into the setup program is
    // shown and errors wait for a key; the diskette drives are sought and tried before C, at full speed with the caches
    // and the fast A20; and the coprocessor is looked for.
    put_cmos(kAmiStart, 0x2A);
    put_cmos(kAmiOptions, 0x7E);
    put_cmos(kAmiCoprocessor, config_.model == Model::kAt486 ? 0x02 : 0x01);
    put_cmos(kAmiColors, 0x07);
  }

  const auto kept = clock_.ram();
  int sum = 0;
  for (std::size_t index = kDisketteTypes; index < kChecksum; ++index) {
    sum += kept[index - 14];
  }
  put_cmos(kChecksum, sum >> 8);
  put_cmos(kChecksum + 1, sum & 0xFF);
  if (ami) {
    // Their own settings have a sum too, which mustn't be 0.
    sum = 0;
    for (std::size_t index = kAmiSettings; index < kAmiChecksum; ++index) {
      sum += kept[index - 14];
    }
    put_cmos(kAmiChecksum, sum >> 8);
    put_cmos(kAmiChecksum + 1, sum & 0xFF);
  }
}

void AtBoard::attach_fixed_disks() {
  for (std::size_t drive = 0; drive < devices::AtFixedDisk::kDrives; ++drive) {
    fixed_disk_.attach(drive, static_cast<int>(drive) < config_.hard_disks ? disks_.hard_disk(drive) : nullptr);
  }
}

void AtBoard::set_display(Mda::Phosphor phosphor, bool text_color) {
  if (color_) {
    color_->set_text_burst(text_color);
  } else if (monochrome_) {
    monochrome_->set_phosphor(phosphor);
  }
}

void AtBoard::update_input(const emu::InputFrame& input) {
  keys_.update(input, controller_.keyboard());
  if (pointer_) {
    const int buttons = (input.pressed(pointer_->left) ? devices::Ps2Mouse::kLeft : 0) |
                        (input.pressed(pointer_->right) ? devices::Ps2Mouse::kRight : 0);
    pointer_->mouse.move(input.axis(pointer_->axis_x), input.axis(pointer_->axis_y),
                         static_cast<std::uint8_t>(buttons));
  }
  game_port_.update(input);
  serial_.update(input);
  schedule();
}

std::vector<std::uint8_t> AtBoard::save_ram() const {
  const auto kept = clock_.ram();
  std::vector<std::uint8_t> bytes(kept.begin(), kept.end());
  bytes.insert(bytes.end(), high_cmos_.begin(), high_cmos_.end());
  return bytes;
}

void AtBoard::load_save_ram(std::span<const std::uint8_t> data) {
  constexpr std::size_t kLow = devices::Mc146818::kRamSize;
  if (data.size() != kLow + kHighCmos) {
    return;
  }
  clock_.set_ram(data.first(kLow));
  std::ranges::copy(data.subspan(kLow), high_cmos_.begin());
  write_configuration();
}

// ---- time ----

void AtBoard::schedule() {
  // One by one: with so few, the library's own search of a list takes longer.
  next_event_ = std::min(std::min(timer_event_, video_event_), slow_time_ + kSlowStep);
  next_event_ = std::min(std::min(next_event_, disks_.next_event()), serial_.next_event());
  next_event_ = std::min(next_event_, parallel_.next_event());
  if (fixed_disk_.next_event() != devices::AtFixedDisk::kNever) {
    next_event_ = std::min(next_event_, fixed_disk_.next_event() * kMicrosecond);
  }
  if (disc_drive_ && disc_drive_->next_event() != devices::AtapiDrive::kNever) {
    next_event_ = std::min(next_event_, disc_drive_->next_event() * kMicrosecond);
  }
  next_event_ = std::min(next_event_, cards_.next_event());
}

void AtBoard::run_events(std::int64_t time) {
  now_ = time;
  // Nearly every event is the timer's alone.
  if (timer_event_ <= time) {
    const bool timer_alone = next_event_ == timer_event_;
    run_timer();
    if (timer_alone && !dma_.active()) {
      const std::int64_t others = std::min(std::min(video_event_, slow_time_ + kSlowStep), disks_.next_event());
      if (others > timer_event_ && serial_.next_event() > timer_event_ && parallel_.next_event() == kNever &&
          fixed_disk_.next_event() == devices::AtFixedDisk::kNever && cards_.next_event() > timer_event_ &&
          (!disc_drive_ || disc_drive_->next_event() == devices::AtapiDrive::kNever)) {
        next_event_ = timer_event_;
        return;
      }
    }
  }
  if (video_event_ <= time) {
    run_video();
  }
  if (slow_time_ + kSlowStep <= time) {
    run_slow_chips();
  }
  if (disks_.next_event() <= time) {
    run_disks();
  }
  if (serial_.next_event() <= time) {
    serial_.run_to(time);
  }
  parallel_.run_to(time);
  run_fixed_disk();
  if (disc_drive_ && disc_drive_->next_event() <= now_ / kMicrosecond) {
    run_disc_drive();
  }
  if (cards_.next_event() <= time) {
    run_sound_cards();
  }
  if (dma_.active() || wide_dma_.active()) {
    run_dma();
  }
  update_requests();
  schedule();
}

void AtBoard::run_timer() {
  while (timer_time_ <= now_) {
    // The clocks at which no output changes go by at once.
    const std::int64_t due = (now_ - timer_time_) / kTimerTicks + 1;
    const auto quiet = static_cast<int>(std::min<std::int64_t>(due, quiet_timer_clocks()));
    if (quiet > 0) {
      for (int channel = 0; channel < 3; ++channel) {
        timer_.skip(channel, quiet);
      }
      timer_time_ += quiet * kTimerTicks;
      timer_ticks_ += quiet;
      continue;
    }
    timer_time_ += kTimerTicks;
    ++timer_ticks_;
    const bool refreshing = timer_.output(1);
    const bool ticking = timer_.output(0);
    (void)timer_.clock(0);
    (void)timer_.clock(1);
    (void)timer_.clock(2);
    if (timer_.output(0) != ticking) {
      pic_.set_request(kTimer, timer_.output(0));
    }
    if (!refreshing && timer_.output(1)) {
      refresh_ = !refresh_;
      stall_ +=
          static_cast<int>(kRefreshCycle * std::max(kProcessor8, config_.processor_ticks) / config_.processor_ticks);
    }
    update_speaker();
  }
  timer_event_ = timer_time_ + quiet_timer_clocks() * kTimerTicks;
}

int AtBoard::quiet_timer_clocks() const {
  return std::min(std::min(timer_.quiet_clocks(0), timer_.quiet_clocks(1)), timer_.quiet_clocks(2));
}

void AtBoard::run_video() {
  if (graphics_) {
    graphics_->run_to(now_);
    video_event_ = std::max(graphics_->next_event(), now_ + 1);
  } else if (color_) {
    color_->run_to(now_);
    video_event_ = now_ + kColorLine;
  } else {
    monochrome_->run_to(now_);
    video_event_ = now_ + kMonochromeLine;
  }
}

void AtBoard::run_slow_chips() {
  const std::int64_t microseconds = (now_ - slow_time_) / kMicrosecond;
  if (microseconds > 0) {
    clock_.advance(static_cast<int>(microseconds));
    controller_.advance(static_cast<int>(microseconds));
    if (pointer_) {
      devices::Ps2Mouse& mouse = pointer_->mouse;
      if (std::uint8_t value = 0; controller_.take_auxiliary(value)) {
        mouse.receive(value);
      }
      mouse.advance(static_cast<int>(microseconds));
      if (mouse.has_byte() && controller_.auxiliary_ready()) {
        controller_.send_auxiliary(mouse.take_byte());
      }
    }
    slow_time_ += microseconds * kMicrosecond;
  }
  update_a20();
}

void AtBoard::run_disks() {
  disks_.run_to(now_);
  dma_.set_dreq(kDisketteChannel, disks_.data_request());
  if (disks_.take_hard_disk_change()) {
    attach_fixed_disks();
    write_configuration(); // for the next start, which a disk that is in from the beginning is in time for
  }
  if (disc_drive_ && disks_.take_disc_change()) {
    run_disc_drive();
    disc_drive_->insert(disks_.disc());
  }
}

void AtBoard::run_sound_cards() {
  cards_.run_to(now_);
  if (const devices::SoundBlaster* blaster = cards_.blaster(); blaster != nullptr) {
    dma_.set_dreq(cards_.byte_channel(), blaster->byte_request());
    if (cards_.word_channel() >= kFirstWideChannel) {
      wide_dma_.set_dreq(cards_.word_channel() - kFirstWideChannel, blaster->word_request());
    }
  }
  if (const devices::GravisUltrasound* card = cards_.ultrasound(); card != nullptr) {
    const int channel = card->dma_channel();
    const bool shared = channel == cards_.byte_channel() || channel == cards_.word_channel();
    if (card->data_request() || !shared) {
      if (channel >= kFirstWideChannel) {
        wide_dma_.set_dreq(channel - kFirstWideChannel, card->data_request());
      } else if (channel >= 0) {
        dma_.set_dreq(channel, card->data_request());
      }
    }
  }
}

void AtBoard::run_disc_drive() {
  const std::int64_t end = now_ / kMicrosecond;
  while (true) {
    const std::int64_t time = std::min(disc_drive_->next_event(), end);
    mix_disc(time * kMicrosecond);
    disc_drive_->run_to(time);
    if (disc_drive_->audio_frames() != disc_frame_) {
      disc_frame_ = disc_drive_->audio_frames();
      disc_sample_ = 0;
    }
    if (time == end) {
      break;
    }
  }
}

// The disc's sound goes out by the wire from the drive to the sound card.
void AtBoard::mix_disc(std::int64_t time) {
  constexpr std::int64_t kSamplesPerSecond = 44'100;
  constexpr int kLevel = 14'000;
  const auto put = [&](int left, int right, std::int64_t at) {
    if (left != disc_left_ || right != disc_right_) {
      const std::int64_t place = std::max<std::int64_t>(at - sound_start_, 0) / SoundCards::kSoundTicks;
      synth_.add_delta(static_cast<std::uint32_t>(place), left - disc_left_, right - disc_right_);
      disc_left_ = left;
      disc_right_ = right;
    }
  };
  const std::span<const std::int16_t> samples = disc_drive_->audio();
  if (samples.empty()) {
    put(0, 0, time);
    return;
  }
  const devices::SoundBlaster::Gain gain =
      cards_.blaster() != nullptr ? cards_.blaster()->cd_gain() : devices::SoundBlaster::Gain{};
  const std::int64_t start = disc_drive_->audio_start() * kMicrosecond;
  while (disc_sample_ < devices::AtapiDrive::kSamplesPerFrame) {
    const std::int64_t at = start + disc_sample_ * kTicksPerSecond / kSamplesPerSecond;
    if (at > time) {
      break;
    }
    const auto pair = static_cast<std::size_t>(disc_sample_) * 2;
    put(samples[pair] * kLevel / 32768 * gain.left / 256, samples[pair + 1] * kLevel / 32768 * gain.right / 256, at);
    ++disc_sample_;
  }
}

void AtBoard::run_fixed_disk() {
  fixed_disk_.run_to(now_ / kMicrosecond);
  disks_.set_hard_disk_activity(fixed_disk_.busy(), fixed_disk_.steps_taken());
}

namespace {

// The second controller moves words: its addresses are the bus's from the second line up.
struct WideBus {
  AtBoard& board;
  std::uint16_t dma_memory_read(int channel, std::uint16_t address) {
    const std::uint32_t place = board.wide_dma_address(channel, address);
    return static_cast<std::uint16_t>(board.peek(place) | board.peek(place + 1) << 8);
  }
  void dma_memory_write(int channel, std::uint16_t address, std::uint16_t value) {
    const std::uint32_t place = board.wide_dma_address(channel, address);
    board.poke(place, static_cast<std::uint8_t>(value));
    board.poke(place + 1, static_cast<std::uint8_t>(value >> 8));
  }
  std::uint16_t dma_device_read(int channel) { return board.wide_dma_read(channel); }
  void dma_device_write(int channel, std::uint16_t value) { board.wide_dma_write(channel, value); }
  void dma_end(int channel) { board.wide_dma_end(channel); }
};

} // namespace

// The EGA notices a request at one of the processor's turns and serves it by the next, and the processor sees that a
// clock later. That a byte takes two turns is what TOPBENCH's figures of real ATs come to (docs/ibmpc.md, section 10):
// they are the same at 6 and at 8 MHz.
int AtBoard::video_waits(std::int64_t time) const {
  const int slot = slot_waits(wide_video());
  if (config_.video != AtVideo::kEga) {
    return slot;
  }
  // The processor counts its own cycle after this, so the next access of an instruction seems to start that much early.
  const std::int64_t asked = time + kOwnCycle * config_.processor_ticks;
  const std::int64_t turn = graphics_->processor_turn();
  const std::int64_t served = ((asked + turn - 1) / turn + 1) * turn;
  const auto clocks = static_cast<int>((served - asked + config_.processor_ticks - 1) / config_.processor_ticks);
  return std::max(slot, clocks + 1);
}

// A controller takes the bus between two instructions, and the processor waits for it.
void AtBoard::run_dma() {
  int clocks = 0;
  while (dma_.active() && clocks < kMostDmaClocks) {
    dma_.set_hlda(dma_.hrq());
    dma_.clock(*this);
    ++clocks;
    if (!dma_.hrq()) {
      break;
    }
  }
  dma_.set_hlda(false);
  WideBus bus{*this};
  while (wide_dma_.active() && clocks < kMostDmaClocks) {
    wide_dma_.set_hlda(wide_dma_.hrq());
    wide_dma_.clock(bus);
    ++clocks;
    if (!wide_dma_.hrq()) {
      break;
    }
  }
  wide_dma_.set_hlda(false);
  const std::int64_t ticks = clocks * kDmaClock * std::max(kProcessor8, config_.processor_ticks);
  stall_ += static_cast<int>(ticks / config_.processor_ticks);
}

void AtBoard::update_requests() {
  pic_.set_request(kKeyboard, controller_.keyboard_interrupt());
  pic_.set_request(kSerial, serial_.requests() && serial_.connected());
  pic_.set_request(kDiskette, disks_.interrupt());
  pic_.set_request(kSerial2, cards_.requests(kSerial2));
  pic_.set_request(kPrinter, parallel_.interrupt() || cards_.requests(kPrinter));
  pic_.set_request(kPrinter2, cards_.requests(kPrinter2));
  slave_pic_.set_request(kClock, clock_.irq());
  slave_pic_.set_request(kVertical, (graphics_ && graphics_->interrupt()) || cards_.midi_interrupt() ||
                                        cards_.requests(kVertical + 8));
  slave_pic_.set_request(kFree10, cards_.requests(kFree10 + 8));
  slave_pic_.set_request(kFree11, cards_.requests(kFree11 + 8));
  slave_pic_.set_request(kMouse, controller_.mouse_interrupt() || cards_.requests(kMouse + 8));
  slave_pic_.set_request(kCoprocessor, coprocessor_failed_);
  slave_pic_.set_request(kFixedDisk, fixed_disk_.interrupt());
  slave_pic_.set_request(kDisc, (disc_drive_ && disc_drive_->interrupt()) || cards_.requests(kDisc + 8));
  pic_.set_request(kSecond, slave_pic_.interrupt());
}

void AtBoard::update_speaker() {
  const bool level = timer_.output(2) && (port_b_ & kSpeakerData) != 0;
  if (level != speaker_) {
    speaker_ = level;
    const int step = level ? kSpeakerLevel : -kSpeakerLevel;
    synth_.add_delta(static_cast<std::uint32_t>(timer_ticks_ * kSoundPerTimer), step, step);
  }
}

// ---- the processor's lines ----

std::uint8_t AtBoard::acknowledge_interrupt() {
  std::uint8_t vector = 0;
  for (int pulse = 0; pulse < 2; ++pulse) {
    vector = pic_.inta();
    if (pic_.cascade() == kSecond) {
      vector = slave_pic_.inta();
    }
  }
  update_requests();
  return vector;
}

bool AtBoard::take_processor_reset() {
  const bool reset = controller_.take_reset() || reset_requested_;
  reset_requested_ = false;
  return reset;
}

bool AtBoard::take_map_change() {
  const bool changed = map_changed_;
  map_changed_ = false;
  return changed;
}

int AtBoard::take_stall() {
  const int clocks = stall_;
  stall_ = 0;
  return clocks;
}

void AtBoard::coprocessor_error() {
  coprocessor_failed_ = true;
  update_requests();
}

// ---- memory ----

std::uint32_t AtBoard::gated(std::uint32_t address) const { return a20_ ? address : address & ~kA20; }

std::size_t AtBoard::ram_place(std::uint32_t address) const {
  if (address < kConventionalEnd) {
    return address < config_.base_bytes ? address : kNowhere;
  }
  const std::uint32_t extended = address - kExtendedStart;
  return address >= kExtendedStart && extended < config_.extended_bytes ? config_.base_bytes + extended : kNowhere;
}

bool AtBoard::is_rom(std::uint32_t address) const {
  return address >= kRomStart && address < kExtendedStart && rom_pages_[(address - kRomStart) >> kPageBits];
}

const std::uint8_t* AtBoard::read_page(std::uint32_t address) const {
  address = gated(address) & ~((1U << kPageBits) - 1);
  if (address >= kHighRom) {
    return &rom_[(address & (kRomBytes / 2 - 1)) + kRomBytes / 2]; // whatever there is above, on 32 bits of address
  }
  if (is_rom(address)) {
    return &rom_[address - kRomStart];
  }
  const std::size_t place = ram_place(address);
  // The first page holds the BIOS's data, whose reads are watched.
  return place == kNowhere || address == 0 ? nullptr : &ram_[place];
}

std::uint8_t* AtBoard::write_page(std::uint32_t address) {
  address = gated(address) & ~((1U << kPageBits) - 1);
  const std::size_t place = ram_place(address);
  return place == kNowhere ? nullptr : &ram_[place];
}

std::uint8_t AtBoard::read_memory(std::uint32_t address, std::int64_t time) {
  address = gated(address);
  if (address - kKeyBufferPointers < 4) {
    polled_ = true;
  }
  if (address >= kConventionalEnd && address < kVideoEnd) {
    if (graphics_) {
      if (!graphics_->answers(address)) {
        return kOpenBus;
      }
      graphics_->run_to(time);
      return graphics_->read_memory(address);
    }
    if (color_ && address >= kColorMemory) {
      return color_->read_memory(address, time);
    }
  }
  return peek(address);
}

void AtBoard::write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time) {
  address = gated(address);
  if (const std::size_t place = ram_place(address); place != kNowhere) {
    ram_[place] = value;
  } else if (address < kConventionalEnd || address >= kVideoEnd) {
    return;
  } else if (graphics_) {
    if (graphics_->answers(address)) {
      graphics_->run_to(time);
      graphics_->write_memory(address, value);
    }
  } else if (color_) {
    if (address >= kColorMemory) {
      color_->write_memory(address, value, time);
    }
  } else if (address >= kMonochromeMemory && monochrome_->answers(address)) {
    monochrome_->write_memory(address, value, time);
  }
}

std::uint8_t AtBoard::peek(std::uint32_t address) const {
  if (const std::uint8_t* page = read_page(address); page != nullptr) {
    return page[address & ((1U << kPageBits) - 1)];
  }
  if (const std::size_t place = ram_place(address); place != kNowhere) {
    return ram_[place];
  }
  if (address < kConventionalEnd || address >= kVideoEnd) {
    return kOpenBus;
  }
  if (graphics_) {
    return graphics_->answers(address) ? graphics_->peek_memory(address) : kOpenBus;
  }
  if (color_) {
    return address >= kColorMemory ? color_->peek_memory(address) : kOpenBus;
  }
  return address >= kMonochromeMemory && monochrome_->answers(address) ? monochrome_->read_memory(address) : kOpenBus;
}

std::span<std::uint8_t> AtBoard::video_memory() {
  return graphics_ ? std::span(graphics_->memory()) : color_ ? color_->memory() : monochrome_->memory();
}

// ---- DMA ----

namespace {

// Which page register is a channel's: 87h, 83h, 81h and 82h.
constexpr std::array<std::size_t, 4> kPageRegisters{7, 3, 1, 2};

} // namespace

std::uint8_t AtBoard::dma_memory_read(int channel, std::uint16_t address) {
  const std::uint32_t page = pages_[kPageRegisters[static_cast<std::size_t>(channel)]];
  return read_memory(page << 16 | address, now_);
}

void AtBoard::dma_memory_write(int channel, std::uint16_t address, std::uint8_t value) {
  const std::uint32_t page = pages_[kPageRegisters[static_cast<std::size_t>(channel)]];
  write_memory(page << 16 | address, value, now_);
}

// The two cards can be set to one channel, and then the one that asks has it.
bool AtBoard::is_ultrasound_channel(int channel) {
  const devices::GravisUltrasound* card = cards_.ultrasound();
  return card != nullptr && card->dma_channel() == channel && card->data_request();
}

std::uint8_t AtBoard::dma_device_read(int channel) {
  std::uint8_t value = kOpenBus;
  if (channel == kDisketteChannel) {
    value = disks_.dma_read();
    dma_.set_dreq(kDisketteChannel, disks_.data_request());
  } else if (is_ultrasound_channel(channel)) {
    value = cards_.ultrasound()->dma_read(now_);
    dma_.set_dreq(channel, cards_.ultrasound()->data_request());
  } else if (channel == cards_.byte_channel()) {
    value = cards_.blaster()->dma_read();
    dma_.set_dreq(channel, cards_.blaster()->byte_request());
  }
  return value;
}

std::uint32_t AtBoard::wide_dma_address(int channel, std::uint16_t address) const {
  constexpr std::array<std::size_t, 4> kWidePageRegisters{15, 11, 9, 10};
  const std::uint32_t page = pages_[kWidePageRegisters[static_cast<std::size_t>(channel)]];
  return (page & 0xFE) << 16 | static_cast<std::uint32_t>(address) << 1;
}

std::uint16_t AtBoard::wide_dma_read(int channel) {
  if (is_ultrasound_channel(channel + kFirstWideChannel)) {
    devices::GravisUltrasound& card = *cards_.ultrasound();
    const int low = card.dma_read(now_);
    const int high = card.dma_read(now_);
    wide_dma_.set_dreq(channel, card.data_request());
    return static_cast<std::uint16_t>(low | high << 8);
  }
  if (channel + kFirstWideChannel != cards_.word_channel()) {
    return 0xFFFF;
  }
  const std::uint16_t value = cards_.blaster()->dma_read_word();
  wide_dma_.set_dreq(cards_.word_channel() - kFirstWideChannel, cards_.blaster()->word_request());
  return value;
}

void AtBoard::wide_dma_write(int channel, std::uint16_t value) {
  if (is_ultrasound_channel(channel + kFirstWideChannel)) {
    devices::GravisUltrasound& card = *cards_.ultrasound();
    card.dma_write(static_cast<std::uint8_t>(value), now_);
    card.dma_write(static_cast<std::uint8_t>(value >> 8), now_);
    wide_dma_.set_dreq(channel, card.data_request());
    return;
  }
  if (channel + kFirstWideChannel != cards_.word_channel()) {
    return;
  }
  cards_.blaster()->dma_write_word(value);
  wide_dma_.set_dreq(cards_.word_channel() - kFirstWideChannel, cards_.blaster()->word_request());
}

void AtBoard::dma_device_write(int channel, std::uint8_t value) {
  if (channel == kDisketteChannel) {
    disks_.dma_write(value);
    dma_.set_dreq(kDisketteChannel, disks_.data_request());
  } else if (is_ultrasound_channel(channel)) {
    cards_.ultrasound()->dma_write(value, now_);
    dma_.set_dreq(channel, cards_.ultrasound()->data_request());
  } else if (channel == cards_.byte_channel()) {
    cards_.blaster()->dma_write(value);
    dma_.set_dreq(channel, cards_.blaster()->byte_request());
  }
}

void AtBoard::dma_end(int channel) {
  if (channel == kDisketteChannel) {
    disks_.terminal_count();
  } else if (devices::GravisUltrasound* card = cards_.ultrasound(); card != nullptr && card->dma_channel() == channel) {
    card->terminal_count();
    dma_.set_dreq(channel, false);
  }
}

void AtBoard::wide_dma_end(int channel) {
  devices::GravisUltrasound* card = cards_.ultrasound();
  if (card != nullptr && card->dma_channel() == channel + kFirstWideChannel) {
    card->terminal_count();
    wide_dma_.set_dreq(channel, false);
  }
}

// ---- ports ----

// A later chip set answers for no more ports than it has to; the AT's board repeats each chip's through 32 of them.
bool AtBoard::decoded(int port) const {
  if (config_.model == Model::kAt5170) {
    return true;
  }
  const bool controller = (port & 0x60) == 0x20 && (port & 0x1E) != 0; // 22h and up, A2h and up
  return !controller && port != kSystemPort;
}

void AtBoard::update_a20() {
  const bool open = controller_.a20() || (system_port_ & kFastA20) != 0 || (chip_set_a20_ & kChipSetA20) != 0;
  if (open != a20_) {
    a20_ = open;
    map_changed_ = true;
  }
}

std::uint8_t AtBoard::read_board_port(int port) {
  if (!decoded(port)) {
    if (port == kChipSetData && config_.model == Model::kAt386) {
      // No shadow memory, for a BIOS that would keep a disk's shape in it.
      return chip_set_index_ == kChipSetA20Register ? chip_set_a20_ : std::uint8_t{0};
    }
    if (port == kViaData && config_.award && chip_set_index_ == kViaShadowRegister) {
      return 0; // none, for the same reason
    }
    return port == kSystemPort && has_system_port() ? system_port_ : kOpenBus;
  }
  if (port < 0x20) {
    return dma_.read(port & 15);
  }
  if (port < 0x40) {
    return pic_.read(port & 1);
  }
  if (port < 0x60) {
    return timer_.read(port & 3);
  }
  if (port < 0x70) {
    if ((port & 1) != 0) {
      return static_cast<std::uint8_t>((port_b_ & 0x0F) | (refresh_ ? 0x10 : 0) | (timer_.output(2) ? 0x20 : 0));
    }
    run_slow_chips();
    if ((port & 4) != 0) {
      return controller_.read_status();
    }
    polled_ = true;
    return controller_.read_data();
  }
  if (port < 0x80) {
    if ((port & 1) == 0) {
      return kOpenBus;
    }
    run_slow_chips();
    if (cmos_address_ >= kHighCmos) {
      return high_cmos_[cmos_address_ - kHighCmos];
    }
    return clock_.read();
  }
  if (port < 0xA0) {
    return pages_[static_cast<std::size_t>(port & 15)];
  }
  if (port < 0xC0) {
    return slave_pic_.read(port & 1);
  }
  if (port < 0xE0) {
    return wide_dma_.read(port >> 1 & 15);
  }
  return kOpenBus;
}

void AtBoard::write_board_port(int port, std::uint8_t value) {
  if (!decoded(port)) {
    if (port == kSystemPort && has_system_port()) {
      reset_requested_ = reset_requested_ || (value & ~system_port_ & kFastReset) != 0;
      system_port_ = value;
      update_a20();
    } else if ((config_.model == Model::kAt386 && port == kChipSetIndex) || (config_.award && port == kViaIndex)) {
      chip_set_index_ = value;
    } else if (config_.model == Model::kAt386 && port == kChipSetData && chip_set_index_ == kChipSetA20Register) {
      chip_set_a20_ = value;
      update_a20();
    }
    return;
  }
  if (port < 0x20) {
    dma_.write(port & 15, value);
  } else if (port < 0x40) {
    pic_.write(port & 1, value);
  } else if (port < 0x60) {
    timer_.write(port & 3, value, true);
    timer_event_ = timer_time_;
    pic_.set_request(kTimer, timer_.output(0));
    update_speaker();
  } else if (port < 0x70) {
    if ((port & 1) != 0) {
      port_b_ = value;
      timer_.gate(2, (value & kSpeakerGate) != 0);
      timer_event_ = timer_time_;
      update_speaker();
      return;
    }
    run_slow_chips();
    if ((port & 4) != 0) {
      controller_.write_command(value);
    } else {
      controller_.write_data(value);
    }
    run_slow_chips();
  } else if (port < 0x80) {
    run_slow_chips();
    if ((port & 1) == 0) {
      // The first of them have only 64 registers.
      cmos_address_ = value & (config_.model == Model::kAt5170 ? 0x3F : 0x7F);
      clock_.set_address(cmos_address_);
    } else if (cmos_address_ >= kHighCmos) {
      high_cmos_[cmos_address_ - kHighCmos] = value;
    } else {
      clock_.write(value);
    }
  } else if (port < 0xA0) {
    pages_[static_cast<std::size_t>(port & 15)] = value;
  } else if (port < 0xC0) {
    slave_pic_.write(port & 1, value);
  } else if (port < 0xE0) {
    wide_dma_.write(port >> 1 & 15, value);
  } else if (port == 0xF0 || port == 0xF1) {
    coprocessor_failed_ = false;
  }
}

std::uint8_t AtBoard::read_video_port(int port) {
  if (graphics_) {
    graphics_->run_to(now_);
    return graphics_->read_port(port);
  }
  if (color_ && port >= 0x3D0) {
    color_->run_to(now_);
    return color_->read_port(port & 15);
  }
  if (monochrome_ && port < 0x3C0) {
    monochrome_->run_to(now_);
    return monochrome_->read_port(port & 15);
  }
  return kOpenBus;
}

void AtBoard::write_video_port(int port, std::uint8_t value) {
  if (graphics_) {
    graphics_->run_to(now_);
    graphics_->write_port(port, value);
    video_event_ = std::max(graphics_->next_event(), now_ + 1);
  } else if (color_ && port >= 0x3D0) {
    color_->run_to(now_);
    color_->write_port(port & 15, value);
  } else if (monochrome_ && port < 0x3C0) {
    monochrome_->run_to(now_);
    monochrome_->write_port(port & 15, value);
  }
}

std::uint8_t AtBoard::read_port(std::uint16_t address, std::int64_t time) {
  now_ = time;
  const int port = address & 0x3FF;
  std::uint8_t value = kOpenBus;
  // A monochrome adapter brings a printer port of its own.
  const int printer = monochrome_ ? 0x3BC : 0x378;
  if (port < 0x100) {
    run_timer();
    value = read_board_port(port);
  } else if (port >= 0x1F0 && port < 0x1F8 && config_.hard_disks > 0) {
    value = fixed_disk_.read(port & 7, time / kMicrosecond);
  } else if (port >= 0x200 && port < 0x210) {
    polled_ = true;
    return game_port_.read(time);
  } else if (port >= printer && port < printer + 4) {
    return cards_.has_dac() && (port & 3) == 1 ? cards_.dac_status(time) : parallel_.read(port & 3);
  } else if (cards_.answers(port)) {
    value = cards_.read(port, time);
    run_sound_cards();
  } else if (disc_drive_ && port >= 0x170 && port < 0x178) {
    run_disc_drive();
    value = disc_drive_->read(port & 7, time / kMicrosecond);
  } else if (disc_drive_ && port == 0x376) {
    run_disc_drive();
    return disc_drive_->alternate_status();
  } else if (port >= 0x3B0 && port < 0x3E0) {
    value = read_video_port(port);
    if (port != 0x3C2) {
      return value;
    }
  } else if (port == 0x3F6 && config_.hard_disks > 0) {
    run_fixed_disk();
    return fixed_disk_.alternate_status();
  } else if (port >= 0x3F0 && port < 0x3F8) {
    value = disks_.read_port(port & 7, time);
    run_disks();
  } else if (port >= 0x3F8) {
    value = serial_.read(port & 7, time);
  } else {
    return value;
  }
  update_requests();
  schedule();
  return value;
}

void AtBoard::write_port(std::uint16_t address, std::uint8_t value, std::int64_t time) {
  now_ = time;
  const int port = address & 0x3FF;
  const int printer = monochrome_ ? 0x3BC : 0x378;
  if (port < 0x100) {
    run_timer();
    write_board_port(port, value);
  } else if (port >= 0x1F0 && port < 0x1F8 && config_.hard_disks > 0) {
    fixed_disk_.write(port & 7, value, time / kMicrosecond);
  } else if (port >= 0x200 && port < 0x210) {
    game_port_.trigger(time);
    return;
  } else if (port >= printer && port < printer + 3) {
    if (cards_.has_dac()) {
      cards_.write_dac(port & 3, value, time);
    }
    parallel_.write(port & 3, value, time);
  } else if (cards_.answers(port)) {
    cards_.write(port, value, time);
    run_sound_cards();
  } else if (disc_drive_ && port >= 0x170 && port < 0x178) {
    run_disc_drive();
    disc_drive_->write(port & 7, value, time / kMicrosecond);
  } else if (disc_drive_ && port == 0x376) {
    disc_drive_->write_control(value);
  } else if (port >= 0x3B0 && port < 0x3E0) {
    write_video_port(port, value);
  } else if (port == 0x3F6 && config_.hard_disks > 0) {
    fixed_disk_.write_control(value);
  } else if (port >= 0x3F0 && port < 0x3F8) {
    disks_.write_port(port & 7, value, time);
    run_disks();
  } else if (port >= 0x3F8) {
    serial_.write(port & 7, value, time);
  } else {
    return;
  }
  update_requests();
  schedule();
}

std::uint16_t AtBoard::read_wide_port(std::uint16_t port, std::int64_t time) {
  now_ = time;
  const std::uint16_t value =
      port == 0x1F0 ? fixed_disk_.read_data(time / kMicrosecond) : disc_drive_->read_data(time / kMicrosecond);
  update_requests();
  schedule();
  return value;
}

void AtBoard::write_wide_port(std::uint16_t port, std::uint16_t value, std::int64_t time) {
  now_ = time;
  if (port == 0x1F0) {
    fixed_disk_.write_data(value, time / kMicrosecond);
  } else {
    disc_drive_->write_data(value, time / kMicrosecond);
  }
  update_requests();
  schedule();
}

// ---- the frame ----

void AtBoard::begin_frame() {
  cards_.clear_midi();
  polled_ = false;
  parallel_.begin_frame();
}

void AtBoard::end_frame(std::int64_t time) {
  now_ = time;
  run_timer();
  const std::int64_t end = sound_start_ + timer_ticks_ * kTimerTicks;
  if (disc_drive_) {
    run_disc_drive();
  }
  run_sound_cards();
  update_requests();
  schedule();
  cards_.end_frame(end);
  samples_ = synth_.end_frame(static_cast<std::uint32_t>(timer_ticks_ * kSoundPerTimer));
  timer_ticks_ = 0;
  sound_start_ = end;
  cards_.begin_frame(end);
}

std::uint32_t AtBoard::fields() const {
  return graphics_ ? graphics_->fields() : color_ ? color_->fields() : monochrome_->fields();
}

emu::VideoView AtBoard::video() const {
  return graphics_ ? graphics_->video() : color_ ? color_->video() : monochrome_->video();
}

Rational AtBoard::refresh_rate() const {
  if (monochrome_) {
    return {16'257'000, 882 * 370};
  }
  if (color_) {
    return {157'500'000, 11 * 912 * 262};
  }
  // The mode that the BIOS starts in.
  return config_.video == AtVideo::kEga ? Rational{16'257'000, 744 * 366} : Rational{28'322'000, 900 * 449};
}

void AtBoard::sync_state(emu::StateArchive& archive) {
  archive.section("at_board", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("now", now_);
    archive.sync("timer_time", timer_time_);
    archive.sync("timer_event", timer_event_);
    archive.sync("video_event", video_event_);
    archive.sync("slow_time", slow_time_);
    archive.sync("stall", stall_);
    keys_.sync_state(archive);
    game_port_.sync_state(archive);
    disks_.sync_state(archive);
    fixed_disk_.sync_state(archive);
    if (graphics_) {
      graphics_->sync_state(archive);
    } else if (color_) {
      color_->sync_state(archive);
    } else {
      monochrome_->sync_state(archive);
    }
    controller_.sync_state(archive);
    if (pointer_) {
      pointer_->mouse.sync_state(archive);
    }
    clock_.sync_state(archive);
    archive.sync_array("high_cmos", std::span(high_cmos_));
    dma_.sync_state(archive);
    wide_dma_.sync_state(archive);
    timer_.sync_state(archive);
    pic_.sync_state(archive);
    slave_pic_.sync_state(archive);
    serial_.sync_state(archive);
    parallel_.sync_state(archive);
    if (x87_) {
      x87_->sync_state(archive);
    }
    archive.sync_array("pages", std::span(pages_));
    archive.sync("port_b", port_b_);
    archive.sync("cmos_address", cmos_address_);
    archive.sync("refresh", refresh_);
    archive.sync("a20", a20_);
    archive.sync("chip_set_index", chip_set_index_);
    archive.sync("chip_set_a20", chip_set_a20_);
    archive.sync("system_port", system_port_);
    archive.sync("reset_requested", reset_requested_);
    archive.sync("coprocessor_failed", coprocessor_failed_);
    archive.sync("timer_ticks", timer_ticks_);
    archive.sync("speaker", speaker_);
    archive.sync("sound_start", sound_start_);
    synth_.sync_state(archive);
    cards_.sync_state(archive);
    if (disc_drive_) {
      disc_drive_->sync_state(archive);
      archive.sync("disc_frame", disc_frame_);
      archive.sync("disc_sample", disc_sample_);
      archive.sync("disc_left", disc_left_);
      archive.sync("disc_right", disc_right_);
    }
  });
  if (archive.is_reading()) {
    (void)disks_.take_hard_disk_change();
    for (std::size_t drive = 0; drive < devices::AtFixedDisk::kDrives; ++drive) {
      fixed_disk_.reattach(drive, static_cast<int>(drive) < config_.hard_disks ? disks_.hard_disk(drive) : nullptr);
    }
    if (disc_drive_) {
      (void)disks_.take_disc_change();
      disc_drive_->reattach(disks_.disc());
    }
    map_changed_ = true;
    schedule();
  }
}

} // namespace vitrine::cores::ibmpc
