// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/pc98.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::cores {
namespace {

using Settings = std::vector<std::pair<std::string, std::string>>;

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
constexpr std::size_t kTrackBytes = 8 * 1024;

host::SessionOptions options() {
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions result;
  result.firmware = manager.provider(pc98_factory().firmware());
  return result;
}

bool has_firmware() {
  const auto firmware = options().firmware;
  return std::ranges::all_of(pc98_factory().firmware(), [&](const emu::FirmwareRequirement& file) {
    return !file.required || firmware(file.id).has_value();
  });
}

std::unique_ptr<host::Session> make(const Settings& settings) {
  const auto& factory = pc98_factory();
  emu::SettingsValues sync(factory.sync_schema());
  for (const auto& [name, value] : settings) {
    sync.set_from_string(name, value);
  }
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
}

std::vector<std::uint8_t> load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input, {});
  }
}

void type(host::Session& session, std::string_view text) {
  for (const char letter : text) {
    const std::string name = letter == ' ' ? "Key SPACE" : letter == '\n' ? "Key RETURN" : std::string("Key ") + letter;
    const auto button = session.core().controller().find_button(name);
    REQUIRE(button.has_value());
    auto input = session.make_input();
    input.set_pressed(*button, true);
    for (int i = 0; i < 4; ++i) {
      session.run_frame(input, {});
    }
    run(session, 6);
  }
}

std::uint32_t peek(host::Session& session, std::uint32_t address) {
  return session.core().service<emu::MemoryDomains>()->find("System Bus")->peek(address);
}

// The text screen's 8-bit characters, 80 a line; everything else is a full stop.
std::string text_screen(host::Session& session) {
  std::string result;
  for (std::uint32_t cell = 0; cell < 80 * 25; ++cell) {
    const std::uint32_t low = peek(session, 0xA0000 + cell * 2);
    const std::uint32_t high = peek(session, 0xA0001 + cell * 2);
    result += high == 0 && low >= 0x20 && low < 0x7F ? static_cast<char>(low) : '.';
  }
  return result;
}

// Each way that a processor of the machines can be had.
std::vector<Settings> machines() {
  return {{{"model", "vm"}, {"speed", "10"}},
          {{"model", "vm"}, {"speed", "8"}},
          {{"model", "ux"}, {"processor", "286"}},
          {{"model", "ux"}, {"processor", "v30"}},
          {{"model", "us"}},
          {{"model", "fs"}},
          {{"model", "bx2"}, {"rom_basic", "true"}},
          {{"model", "as"}, {"rom_basic", "true"}},
          {{"model", "ce2"}, {"rom_basic", "true"}}};
}

// A 1.2 MB disk that copies its first sector to the second, then puts each key typed on the screen. The BIOS loads the
// first sector at 1FC0:0000.
std::vector<std::uint8_t> boot_disk() {
  constexpr std::uint8_t kProgram[] = {
      0x8C, 0xC8, 0x8E, 0xC0, 0x8E, 0xD8, // mov ax,cs; mov es,ax; mov ds,ax
      0x31, 0xED,                         // xor bp,bp
      0xBB, 0x00, 0x04,                   // mov bx,1024 bytes
      0xB9, 0x00, 0x03,                   // mov cx,sector size 3, cylinder 0
      0xBA, 0x02, 0x00,                   // mov dx,head 0, sector 2
      0xB8, 0x90, 0x55,                   // mov ax,write with a seek, drive 0
      0xCD, 0x1B,                         // int 1Bh
      0x9C, 0x58, 0xA3, 0x00, 0x03,       // pushf; pop ax; mov [300h],ax
      0xB4, 0x0C, 0xCD, 0x18,             // text display on
      0x31, 0xFF,                         // xor di,di
      0xB8, 0x00, 0xA0, 0x8E, 0xC0,       // mov ax,A000h; mov es,ax
      0xB4, 0x00, 0xCD, 0x18,             // wait for a key
      0x30, 0xE4, 0xAB, 0xEB, 0xF7,       // xor ah,ah; stosw; again
  };
  std::vector<std::uint8_t> image(77 * 2 * kTrackBytes);
  std::ranges::copy(kProgram, image.begin());
  return image;
}

// A hard disk with nothing on it: Anex86's 4 KB header, then the sectors.
std::vector<std::uint8_t> blank_hard_disk(int sector_bytes, int sectors, int heads, int cylinders) {
  constexpr std::size_t kHeader = 4096;
  const int bytes = sector_bytes * sectors * heads * cylinders;
  std::vector<std::uint8_t> image(kHeader + static_cast<std::size_t>(bytes));
  const auto put = [&](std::size_t offset, int value) {
    for (std::size_t i = 0; i < 4; ++i) {
      image[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
  };
  put(0x08, static_cast<int>(kHeader));
  put(0x0C, bytes);
  put(0x10, sector_bytes);
  put(0x14, sectors);
  put(0x18, heads);
  put(0x1C, cylinders);
  return image;
}

// A disk that writes its first 1 KB to the hard disk from sector 4, reads it back to 0800h and verifies it, by the
// BIOS and in its linear way of counting. The IDE BIOSes refuse sectors of 512 bytes until call 8Eh. The answers go
// to 0300h, 0302h and 0304h.
std::vector<std::uint8_t> hard_disk_test_disk() {
  constexpr std::uint8_t kProgram[] = {
      0x8C, 0xC8, 0x8E, 0xC0, 0x8E, 0xD8, // mov ax,cs; mov es,ax; mov ds,ax
      0xB8, 0x00, 0x8E, 0xCD, 0x1B,       // mov ax,the disk's own sector size, hard disk 0; int 1Bh
      0x31, 0xED,                         // xor bp,bp
      0xBB, 0x00, 0x04,                   // mov bx,1024 bytes
      0xB9, 0x04, 0x00,                   // mov cx,sector 4
      0x31, 0xD2,                         // xor dx,dx
      0xB8, 0x00, 0x05, 0xCD, 0x1B,       // mov ax,write, hard disk 0; int 1Bh
      0x9C, 0x58, 0xA3, 0x00, 0x03,       // pushf; pop ax; mov [300h],ax
      0xBD, 0x00, 0x08,                   // mov bp,800h
      0xB8, 0x00, 0x06, 0xCD, 0x1B,       // mov ax,read; int 1Bh
      0x9C, 0x58, 0xA3, 0x02, 0x03,       // pushf; pop ax; mov [302h],ax
      0xB8, 0x00, 0x01, 0xCD, 0x1B,       // mov ax,verify; int 1Bh
      0x9C, 0x58, 0xA3, 0x04, 0x03,       // pushf; pop ax; mov [304h],ax
      0xEB, 0xFE,                         // stay here
  };
  std::vector<std::uint8_t> image(77 * 2 * kTrackBytes);
  std::ranges::copy(kProgram, image.begin());
  image[0x300] = image[0x302] = image[0x304] = 0xFF;
  for (std::size_t i = 0x310; i < 1024; ++i) {
    image[i] = static_cast<std::uint8_t>(i * 7);
  }
  return image;
}

struct PortWrite {
  int port;
  int value;
};

// A disk that waits for a key, writes to the ports it is given and then, if asked, fills the -86's sample queue with a
// square wave of 128 stereo samples and starts it.
std::vector<std::uint8_t> sound_test_disk(std::span<const PortWrite> writes, bool samples) {
  constexpr std::uint8_t kProgram[] = {
      0x8C, 0xC8, 0x8E, 0xD8, // mov ax,cs; mov ds,ax
      0xB4, 0x00, 0xCD, 0x18, // wait for a key
      0xBE, 0x00, 0x01,       // mov si,100h
      0xAD, 0x85, 0xC0,       // next: lodsw; test ax,ax
      0x74, 0x0D,             // jz samples
      0x89, 0xC2, 0xAC, 0xEE, // mov dx,ax; lodsb; out dx,al
      0xB9, 0x40, 0x00,       // mov cx,64
      0xE4, 0x5F, 0xE2, 0xFC, // wait: in al,5Fh; loop wait
      0xEB, 0xEE,             // jmp next
      0xAC, 0x84, 0xC0,       // samples: lodsb; test al,al
      0x74, 0x15,             // jz done
      0xBA, 0x6C, 0xA4,       // mov dx,A46Ch
      0xB9, 0x00, 0x80,       // mov cx,32768
      0x88, 0xC8, 0x24, 0x80, // fill: mov al,cl; and al,80h
      0x34, 0x40, 0xEE,       // xor al,40h; out dx,al
      0xE2, 0xF7,             // loop fill
      0xBA, 0x68, 0xA4,       // mov dx,A468h
      0xB0, 0x80, 0xEE,       // mov al,80h; out dx,al
      0xEB, 0xFE,             // done: stay here
  };
  std::vector<std::uint8_t> image(77 * 2 * kTrackBytes);
  std::ranges::copy(kProgram, image.begin());
  std::size_t at = 0x100;
  for (const PortWrite& write : writes) {
    image[at++] = static_cast<std::uint8_t>(write.port);
    image[at++] = static_cast<std::uint8_t>(write.port >> 8);
    image[at++] = static_cast<std::uint8_t>(write.value);
  }
  image[at + 2] = samples ? 1 : 0; // after the zero that ends them
  return image;
}

// A disk that waits for a key and then has the PC-9821Ce2's CD-ROM drive, the first on the second cable, play the
// disc's first six seconds.
std::vector<std::uint8_t> cd_audio_disk() {
  constexpr std::uint8_t kProgram[] = {
      0x8C, 0xC8, 0x8E, 0xD8,       // mov ax,cs; mov ds,ax
      0xB4, 0x00, 0xCD, 0x18, 0xFA, // wait for a key; cli
      0xBA, 0x32, 0x04, 0xB0, 0x01, // mov dx,432h; mov al,1
      0xEE,                         // out dx,al: the second cable
      0xBA, 0x4C, 0x06, 0xB0, 0xA0, // mov dx,64Ch; mov al,A0h
      0xEE,                         // out dx,al: the first drive
      0xBE, 0x00, 0x01,             // mov si,100h
      0xBB, 0x02, 0x00,             // mov bx,2 packets
      0xBA, 0x4E, 0x06,             // next: mov dx,64Eh
      0xEC, 0xA8, 0x80, 0x75, 0xFB, // busy: in al,dx; test al,80h; jnz busy
      0xB0, 0xA0, 0xEE,             // mov al,A0h; out dx,al: a packet comes
      0xEC, 0x24, 0x88, 0x3C, 0x08, // wait: in al,dx; and al,88h; cmp al,8
      0x75, 0xF9,                   // jne wait
      0xBA, 0x40, 0x06,             // mov dx,640h
      0xB9, 0x06, 0x00, 0xF3, 0x6F, // mov cx,6; rep outsw
      0x4B, 0x75, 0xE3,             // dec bx; jnz next
      0xEB, 0xFE,                   // stay here
  };
  // TEST UNIT READY, to be told of the new disc; PLAY AUDIO MSF from 00:02:00 to 00:08:00.
  constexpr std::uint8_t kPackets[24] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x47, 0, 0, 0, 2, 0, 0, 8, 0};
  std::vector<std::uint8_t> image(77 * 2 * kTrackBytes);
  std::ranges::copy(kProgram, image.begin());
  std::ranges::copy(kPackets, image.begin() + 0x100);
  return image;
}

// The pitch of what the left channel plays for `frames`, from its rising edges.
double pitch(host::Session& session, int frames) {
  std::vector<double> left;
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input, {});
    const auto samples = session.core().audio().samples;
    for (std::size_t j = 0; j < samples.size(); j += 2) {
      left.push_back(samples[j]);
    }
  }
  const auto [low, high] = std::ranges::minmax(left);
  const double middle = (low + high) / 2;
  const double margin = (high - low) / 4;
  if (margin < 100) {
    return 0;
  }
  double first = -1;
  double last = -1;
  int edges = 0;
  bool below = false;
  for (std::size_t i = 1; i < left.size(); ++i) {
    below = below || left[i] < middle - margin;
    if (below && left[i] >= middle) {
      below = false;
      const double at = static_cast<double>(i) - (left[i] - middle) / (left[i] - left[i - 1]);
      first = first < 0 ? at : first;
      last = at;
      ++edges;
    }
  }
  return edges < 2 ? 0 : (edges - 1) * emu::kAudioSampleRate / (last - first);
}

std::string name_of(const Settings& settings) {
  std::string result;
  for (const auto& [name, value] : settings) {
    result += name + "=" + value + " ";
  }
  return result;
}

} // namespace

TEST_CASE("Each PC-98 starts to BASIC and runs a typed line (local)", "[pc98]") {
  if (!has_firmware()) {
    SKIP("Local PC-98 ROMs unavailable");
  }
  for (const Settings& settings : machines()) {
    CAPTURE(name_of(settings));
    auto session = make(settings);
    run(*session, 1200);
    // It asks how many files there may be before it says what it is.
    type(*session, "\n");
    run(*session, 60);
    const std::string start = text_screen(*session);
    CAPTURE(start);
    CHECK(start.find("BASIC") != std::string::npos);
    type(*session, "PRINT 12345-345\n");
    run(*session, 30);
    const std::string answer = text_screen(*session);
    CAPTURE(answer);
    CHECK(answer.find(" 12000") != std::string::npos);
  }
}

TEST_CASE("Each PC-98 starts a disk, writes to it and reads the keyboard (local)", "[pc98]") {
  if (!has_firmware()) {
    SKIP("Local PC-98 ROMs unavailable");
  }
  const auto image = boot_disk();
  for (const Settings& settings : machines()) {
    CAPTURE(name_of(settings));
    auto session = make(settings);
    session->insert_media(0, image, "boot.hdm");
    run(*session, 1200);
    constexpr std::uint32_t kFlags = 0x1FF00;
    CHECK((peek(*session, kFlags) & 1) == 0);
    type(*session, "HELLO 98");
    CHECK(text_screen(*session).starts_with("hello 98"));
    const auto saved = session->core().service<emu::MediaBay>()->written(0, 0);
    REQUIRE(saved.has_value());
    REQUIRE(saved->image.size() == image.size());
    CHECK(std::equal(image.begin(), image.begin() + 1024, saved->image.begin() + 1024));
    CHECK(std::equal(image.begin(), image.begin() + 1024, saved->image.begin()));
  }
}

TEST_CASE("A PC-98 whose processor gives up starts again (local)", "[pc98]") {
  if (!has_firmware()) {
    SKIP("Local PC-98 firmware unavailable");
  }
  constexpr std::uint8_t kCrash[] = {
      0xE6, 0xF2,                   // out F2h,al: address line 20 on, which the ROM's test wants off again
      0x0E, 0x1F,                   // push cs; pop ds
      0x0F, 0x01, 0x1E, 0x00, 0x03, // lidt [300h], where there are only zeros
      0xCC,                         // int 3, three faults in one
  };
  auto session = make({{"model", "as"}});
  std::vector<std::uint8_t> image(77 * 2 * kTrackBytes);
  std::ranges::copy(kCrash, image.begin());
  session->insert_media(0, std::move(image), "crash.hdm");
  int starts = 0;
  bool counting = false;
  for (int i = 0; i < 200 && starts < 3; ++i) {
    run(*session, 20);
    const std::string text = text_screen(*session);
    INFO(text);
    REQUIRE(text.find("LINE ERROR") == std::string::npos);
    const bool now = text.find("MEMORY") != std::string::npos;
    starts += now && !counting ? 1 : 0;
    counting = now;
  }
  CHECK(starts == 3);
}

TEST_CASE("The later PC-98s write, read and verify their hard disks (local)", "[pc98]") {
  if (!has_firmware()) {
    SKIP("Local PC-98 ROMs unavailable");
  }
  struct Fitted {
    const char* model;
    int sector_bytes;
    int sectors;
  };
  const auto program = hard_disk_test_disk();
  for (const Fitted& fitted : {Fitted{"us", 512, 17}, Fitted{"fs", 256, 33}, Fitted{"bx2", 512, 17},
                               Fitted{"as", 512, 17}, Fitted{"ce2", 512, 17}}) {
    CAPTURE(fitted.model);
    auto session = make({{"model", fitted.model}});
    session->insert_media(0, program, "test.hdm");
    session->insert_media(2, blank_hard_disk(fitted.sector_bytes, fitted.sectors, 8, 615), "blank.hdi");
    run(*session, 600);
    // Again from a state: the disk's writes are part of it.
    const auto state = session->save_state();
    run(*session, 900);
    const auto first = session->digest();
    session->load_state(state);
    run(*session, 900);
    CHECK(session->digest() == first);

    constexpr std::uint32_t kProgramAt = 0x1FC00;
    for (std::uint32_t answer = 0x300; answer < 0x306; answer += 2) {
      CAPTURE(answer);
      CHECK((peek(*session, kProgramAt + answer) & 1) == 0);
      CHECK(peek(*session, kProgramAt + answer + 1) != 0); // pushf leaves the upper byte's interrupt flag
    }
    const auto saved = session->core().service<emu::MediaBay>()->written(2, 0);
    REQUIRE(saved.has_value());
    const std::size_t start = 4096 + static_cast<std::size_t>(4 * fitted.sector_bytes);
    REQUIRE(saved->image.size() > start + 1024);
    bool on_disk = true;
    bool read_back = true;
    for (std::uint32_t i = 0x310; i < 1024; ++i) {
      on_disk = on_disk && saved->image[start + i] == program[i];
      read_back = read_back && peek(*session, kProgramAt + 0x800 + i) == program[i];
    }
    CHECK(on_disk);
    CHECK(read_back);
  }
}

TEST_CASE("The PC-98's sound boards play the notes they are given (local)", "[pc98]") {
  if (!has_firmware()) {
    SKIP("Local PC-98 ROMs unavailable");
  }
  struct Note {
    const char* name;
    std::vector<std::pair<int, int>> registers;
    double hertz;
  };
  constexpr double kChipClock = 3'993'600;
  const std::vector<Note> notes{
      // The square waves run from an eighth of the YM2203's clock and count twice to a wave.
      {"SSG", {{7, 0xBE}, {0, 284 & 0xFF}, {1, 284 >> 8}, {8, 15}}, kChipClock / 32 / 284},
      // Algorithm 7 with the fourth operator alone; F-number 1040 in block 4, which the chip steps by at 1/72.
      {"FM",
       {{0x07, 0xBF},
        {0xB0, 0x07},
        {0xB4, 0xC0},
        {0x30, 1},
        {0x34, 1},
        {0x38, 1},
        {0x3C, 1},
        {0x40, 0x7F},
        {0x44, 0x7F},
        {0x48, 0x7F},
        {0x4C, 0},
        {0x5C, 0x1F},
        {0x6C, 0},
        {0x7C, 0},
        {0x8C, 0x0F},
        {0xA4, 0x24},
        {0xA0, 0x10},
        {0x28, 0xF0}},
       1040.0 * 8 * kChipClock / 72 / (1 << 20)},
  };
  const auto measure = [](const char* model, const char* board, std::span<const PortWrite> writes, bool samples) {
    auto session = make({{"model", model}, {"sound", board}});
    session->insert_media(0, sound_test_disk(writes, samples), "sound.hdm");
    run(*session, 1200);
    type(*session, "A");
    return pitch(*session, 12);
  };
  for (const auto& [model, board] : {std::pair{"vm", "26k"}, std::pair{"us", "86"}}) {
    for (const Note& note : notes) {
      CAPTURE(board, note.name);
      std::vector<PortWrite> writes;
      for (const auto& [reg, value] : note.registers) {
        writes.push_back({0x188, reg});
        writes.push_back({0x18A, value});
      }
      CHECK_THAT(measure(model, board, writes, false), Catch::Matchers::WithinRel(note.hertz, 0.002));
    }
  }
  // The -86's samples: 8-bit stereo at 44.1 kHz.
  constexpr PortWrite kQueue[] = {{0xA468, 0x08}, {0xA468, 0}, {0xA466, 0xA0}, {0xA46A, 0x70}};
  CHECK_THAT(measure("us", "86", kQueue, true), Catch::Matchers::WithinRel(25'400'000.0 / 16 / 36 / 128, 0.002));
}

TEST_CASE("The PC-9821s show 480 lines at 31.5 kHz (local)", "[pc98]") {
  if (!has_firmware()) {
    SKIP("Local PC-98 ROMs unavailable");
  }
  constexpr std::uint8_t kProgram[] = {
      0xB8, 0x0C, 0x30, 0xBB, 0x00, 0x32, // mov ax,300Ch; mov bx,3200h: 640 by 480 at 31.5 kHz
      0xCD, 0x18,                         // int 18h
      0xEB, 0xFE,                         // stay here
  };
  std::vector<std::uint8_t> image(77 * 2 * kTrackBytes);
  std::ranges::copy(kProgram, image.begin());
  for (const char* model : {"as", "ce2"}) {
    CAPTURE(model);
    auto session = make({{"model", model}});
    session->insert_media(0, image, "480.hdm");
    run(*session, 1200);
    CHECK(session->core().video().height == 480);
    CHECK_THAT(session->core().refresh_rate().to_double(), Catch::Matchers::WithinAbs(59.94, 0.1));
  }
}

TEST_CASE("The PC-9821Ce2 plays a CD's music (local)", "[pc98]") {
  if (!has_firmware()) {
    SKIP("Local PC-98 ROMs unavailable");
  }
  // A square wave of a hundred samples.
  constexpr std::size_t kSectorBytes = 2352;
  std::vector<std::uint8_t> audio(500 * kSectorBytes);
  for (std::size_t i = 0; i < audio.size(); i += 2) {
    const int level = i / 4 % 100 < 50 ? 8000 : -8000;
    audio[i] = static_cast<std::uint8_t>(level);
    audio[i + 1] = static_cast<std::uint8_t>(level >> 8);
  }
  constexpr std::string_view kCue = "FILE \"a.bin\" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n";
  const std::vector<std::uint8_t> cue(kCue.begin(), kCue.end());
  const std::vector<emu::NamedFile> files{{"disc.cue", cue}, {"a.bin", audio}};
  constexpr std::size_t kCd = 4;

  auto session = make({{"model", "ce2"}});
  auto bundle = session->core().service<emu::MediaBay>()->merge_files(kCd, files);
  REQUIRE(bundle.has_value());
  session->insert_media(0, cd_audio_disk(), "play.hdm");
  session->insert_media(kCd, std::move(*bundle), "disc");
  run(*session, 1200);
  CHECK(pitch(*session, 12) == 0);
  type(*session, "A");
  run(*session, 60);
  CHECK_THAT(pitch(*session, 12), Catch::Matchers::WithinRel(441.0, 0.002));
  // Again from the middle of it.
  const auto state = session->save_state();
  run(*session, 60);
  const auto first = session->digest();
  session->load_state(state);
  run(*session, 60);
  CHECK(session->digest() == first);
  // It stops at the end.
  run(*session, 360);
  CHECK(pitch(*session, 12) == 0);
}

TEST_CASE("Each PC-98 replays exactly from a state (local)", "[pc98]") {
  if (!has_firmware()) {
    SKIP("Local PC-98 ROMs unavailable");
  }
  const auto disk = kLocal / "pc98/extracted/ys/ys.d88";
  for (Settings settings : machines()) {
    const bool later = settings[0].second != "vm" && settings.back().second != "v30";
    settings.emplace_back("sound", later ? "86" : "26k");
    CAPTURE(name_of(settings));
    auto session = make(settings);
    if (std::filesystem::exists(disk)) {
      session->insert_media(0, load(disk), "ys.d88");
    }
    run(*session, 700);
    const auto state = session->save_state();
    const auto play = [&] {
      auto input = session->make_input();
      for (int i = 0; i < 400; ++i) {
        input.set_pressed(i % input.button_count(), i % 7 < 3);
        session->run_frame(input, {});
      }
      return session->digest();
    };
    const auto first = play();
    session->load_state(state);
    CHECK(play() == first);
  }
}

} // namespace vitrine::cores
