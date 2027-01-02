// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Microbee core: each model boots (local firmware), the prompt answers PRINT 6*7 with 42 (the
// monitor on the disk models: CP/M's BASIC-80 / Microbee BASIC), runs are deterministic and states
// replay, real .tap/.bee/.com/.dsk/.img media load, tape loader acceleration gives the same memory
// as real time, a saved tape loads, CP/M lists, runs and writes back a disk, and
// the speaker gives the frame's audio.

#include "cores/microbee/microbee_tape.h"
#include "cores/registry.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <span>
#include <initializer_list>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kFirmware = kLocal / "firmware";
const std::filesystem::path kMedia = kLocal / "microbee";
const std::filesystem::path kTosec = kMedia / "tosec-2025/Applied Technology/MicroBee";
const std::filesystem::path kMameSl = kMedia / "mame-sl";

std::vector<std::string> firmware_ids(std::string_view model) {
  if (model == "mbee") {
    return {"microbee.bas510a", "microbee.bas510b", "microbee.bas510c", "microbee.bas510d", "microbee.charrom.ic13",
            "microbee.prom.ic16"};
  }
  if (model == "mbeeic") {
    return {"microbee.bas522.low", "microbee.bas522e.high", "microbee.telcom10", "microbee.wbee12",
            "microbee.help1",       "microbee.charrom",     "microbee.prom.ic7"};
  }
  if (model == "mbeepc85") {
    return {"microbee.bas525a", "microbee.bas525b", "microbee.telcom321a", "microbee.wbee13r3",
            "microbee.help2",   "microbee.shell",   "microbee.charrom",    "microbee.prom.ic7"};
  }
  if (model == "mbee56") {
    return {"microbee.56kb", "microbee.charrom", "microbee.prom.ic7"};
  }
  return {"microbee.bn54", "microbee.silver", "microbee.charrom", "microbee.prom.ic7"};
}

host::FirmwareManager& firmware_manager() {
  static host::FirmwareManager fw(kFirmware, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  return fw;
}

bool have_firmware(std::string_view model) {
  const auto* factory = cores::find_core("microbee");
  if (factory == nullptr) {
    return false;
  }
  for (const auto& id : firmware_ids(model)) {
    const emu::FirmwareRequirement* found = nullptr;
    for (const auto& req : factory->firmware()) {
      if (req.id == id) {
        found = &req;
        break;
      }
    }
    if (found == nullptr || !firmware_manager().resolve(*found).found()) {
      return false;
    }
  }
  return true;
}

std::unique_ptr<host::Session> boot(const std::string& model,
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  if (!have_firmware(model)) {
    SKIP("the Microbee firmware for " << model << " is not in tests/data/local/firmware");
  }
  const auto* factory = cores::find_core("microbee");
  REQUIRE(factory != nullptr);
  host::SessionOptions options;
  options.firmware = firmware_manager().provider(factory->firmware());
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", model);
  for (const auto& [key, value] : factory->model_sync_defaults(model)) {
    sync.set(key, value);
  }
  for (const auto& [key, value] : settings) {
    sync.set_from_string(key, value);
  }
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::filesystem::path find_file(const std::filesystem::path& dir, const std::string& contains,
                                const std::string& extension) {
  std::error_code ec;
  if (!std::filesystem::exists(dir, ec)) {
    return {};
  }
  for (auto it = std::filesystem::recursive_directory_iterator(dir, ec);
       !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (!it->is_regular_file(ec)) {
      continue;
    }
    const auto name = it->path().filename().string();
    std::string ext = it->path().extension().string();
    if (!ext.empty()) {
      ext.erase(ext.begin());
    }
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name.find(contains) != std::string::npos && ext == extension) {
      return it->path();
    }
  }
  return {};
}

void insert_media(host::Session& session, const std::string& slot_id, const std::filesystem::path& path) {
  auto* bay = session.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t slot = 0;
  bool found = false;
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == slot_id) {
      slot = i;
      found = true;
      break;
    }
  }
  REQUIRE(found);
  auto files = host::read_media_files(path, *bay, slot);
  REQUIRE(!files.empty());
  session.insert_media(slot, std::move(files[0].data), files[0].name, files[0].path);
  for (std::size_t i = 1; i < files.size(); ++i) {
    session.add_media(slot, std::move(files[i].data), files[i].name, files[i].path);
  }
}

void idle(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input);
  }
}

void press(host::Session& session, std::initializer_list<std::string> names, int frames = 6) {
  auto input = session.make_input();
  for (const auto& name : names) {
    const auto button = session.controller().find_button(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input);
  }
  idle(session, 6);
}

// Types capitals, digits, space, Return, double quote and asterisk with the machine's own keys.
void type_text(host::Session& session, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      press(session, {"Key Return"});
    } else if (c == ' ') {
      press(session, {"Key Space"});
    } else if (c == '"') {
      press(session, {"Key Shift", "Key 2"});
    } else if (c == '*') {
      press(session, {"Key Shift", "Key Colon"});
    } else if (c >= '0' && c <= '9') {
      press(session, {std::string("Key ") + c});
    } else if (c >= 'A' && c <= 'Z') {
      press(session, {"Key Shift", std::string("Key ") + c});
    }
  }
}

std::string screen_text(host::Session& session) {
  auto* domains = session.core().service<emu::MemoryDomains>();
  REQUIRE(domains != nullptr);
  auto* vram = domains->find("VRAM");
  REQUIRE(vram != nullptr);
  std::string out;
  out.reserve(vram->size());
  for (std::uint64_t i = 0; i < vram->size(); ++i) {
    const auto value = vram->peek(i);
    out.push_back(value >= 32 && value < 127 ? static_cast<char>(value) : '.');
  }
  return out;
}

std::uint8_t bus_byte(host::Session& session, std::uint16_t address) {
  auto* domains = session.core().service<emu::MemoryDomains>();
  REQUIRE(domains != nullptr);
  auto* bus = domains->find("System Bus");
  REQUIRE(bus != nullptr);
  return bus->peek(address);
}

int run_until(host::Session& session, int limit, const std::function<bool()>& done) {
  const auto input = session.make_input();
  for (int i = 0; i < limit; ++i) {
    session.run_frame(input);
    if (done()) {
      return i + 1;
    }
  }
  return -1;
}

std::unique_ptr<host::Session> boot_to_basic(const std::string& model) {
  auto session = boot(model);
  if (model == "mbeepc85") {
    const int menu =
        run_until(*session, 400, [&] { return screen_text(*session).find("System Menu") != std::string::npos; });
    INFO("PC85 menu frames " << menu);
    REQUIRE(menu > 0);
    press(*session, {"Key Shift", "Key B"}, 6);
    const int ready = run_until(*session, 300, [&] {
      const auto text = screen_text(*session);
      return (text.find("Ready") != std::string::npos || text.find("Basic") != std::string::npos) &&
             text.find(">") != std::string::npos;
    });
    INFO("PC85 Basic frames " << ready);
    REQUIRE(ready > 0);
  } else {
    const int ready = run_until(*session, 450, [&] {
      const auto text = screen_text(*session);
      return (text.find("Basic") != std::string::npos || text.find("Ready") != std::string::npos) &&
             text.find(">") != std::string::npos;
    });
    INFO(model << " Basic frames " << ready);
    REQUIRE(ready > 0);
  }
  idle(*session, 20);
  return session;
}

std::unique_ptr<host::Session> boot_cpm(const std::string& model, const std::filesystem::path& disk) {
  auto session = boot(model);
  insert_media(*session, "disk1", disk);
  const int prompt = run_until(*session, 1600, [&] {
    const auto text = screen_text(*session);
    return text.find("CP/M") != std::string::npos && text.find("A>") != std::string::npos;
  });
  INFO(model << " CP/M prompt frames " << prompt);
  REQUIRE(prompt > 0);
  idle(*session, 20);
  return session;
}

// A short synthetic Microbee .tap: a 300-baud leader and header (the format's speed byte nonzero =
// 1200 baud for the program), and 104 bytes at 1200 baud with the block's CRC. No auto-start.
std::vector<std::uint8_t> make_tap(const std::string& name, const std::vector<std::uint8_t>& program,
                                   std::uint8_t speed = 0xFF) {
  auto crc_over = [](std::span<const std::uint8_t> bytes) {
    std::uint8_t crc = 0;
    for (const auto b : bytes) {
      crc = static_cast<std::uint8_t>((crc - b - 1) & 0xFF);
    }
    return crc;
  };
  const std::size_t blocks = program.size() / 256;
  const std::size_t remainder = program.size() % 256;
  std::vector<std::uint8_t> header(18, 0);
  header[0] = 0x01;
  for (std::size_t i = 0; i < 6; ++i) {
    header[1 + i] = i < name.size() ? static_cast<std::uint8_t>(name[i]) : static_cast<std::uint8_t>(' ');
  }
  header[7] = 'M';
  header[8] = static_cast<std::uint8_t>(remainder);
  header[9] = static_cast<std::uint8_t>(blocks);
  header[10] = 0x00;
  header[11] = 0x09;  // 0x0900
  header[12] = 0x00;
  header[13] = 0x09;
  header[14] = speed;  // 0 = 300 baud; nonzero = 1200 baud
  header[15] = 0x00;  // no auto-start
  header[16] = 0x00;
  header[17] = crc_over(std::span(header).subspan(1, 16));
  std::vector<std::uint8_t> tap = {'T', 'A', 'P', '_', 'D', 'G', 'O', 'S', '_', 'M', 'B', 'E', 'E', 0};
  tap.insert(tap.end(), 63, 0);
  tap.insert(tap.end(), header.begin(), header.end());
  std::size_t at = 0;
  for (std::size_t b = 0; b < blocks; ++b) {
    const auto chunk = std::span(program).subspan(at, 256);
    tap.insert(tap.end(), chunk.begin(), chunk.end());
    tap.push_back(crc_over(chunk));
    at += 256;
  }
  const auto tail = std::span(program).subspan(at);
  tap.insert(tap.end(), tail.begin(), tail.end());
  tap.push_back(crc_over(tail));
  return tap;
}

} // namespace

TEST_CASE("Microbee: the models boot to their prompt (local)", "[microbee][local]") {
  if (!have_firmware("mbee") || !have_firmware("mbeeic") || !have_firmware("mbeepc85")) {
    SKIP("the Microbee firmware is not in tests/data/local/firmware");
  }
  for (const auto& model : {"mbee", "mbeeic"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot_to_basic(model);
      const auto text = screen_text(*session);
      INFO(text);
      CHECK(text.find("Basic") != std::string::npos);
      CHECK(text.find(">") != std::string::npos);
    }
  }
  {
    auto session = boot("mbeepc85");
    const int menu = run_until(*session, 400, [&] {
      const auto text = screen_text(*session);
      return text.find("System Menu") != std::string::npos && text.find("Basic") != std::string::npos;
    });
    INFO("PC85 menu frames " << menu);
    CHECK(menu > 0);
    const auto text = screen_text(*session);
    INFO(text);
    CHECK(text.find("System Menu") != std::string::npos);
  }
}

TEST_CASE("Microbee: PRINT 6*7 answers 42 on every model (local)", "[microbee][local]") {
  for (const auto& model : {"mbee", "mbeeic", "mbeepc85"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot_to_basic(model);
      type_text(*session, "PRINT 6*7\n");
      const int got = run_until(*session, 120, [&] { return screen_text(*session).find("42") != std::string::npos; });
      const auto text = screen_text(*session);
      INFO(text);
      CHECK(got > 0);
    }
  }
  {
    const auto disk = kMameSl / "mbee_flop/mbee_flop/56k.zip";
    if (!have_firmware("mbee56") || !std::filesystem::exists(disk)) {
      SKIP("the 56K/64K firmware or CP/M disk is not in tests/data/local");
    }
    auto session = boot_cpm("mbee56", disk);
    type_text(*session, "MBASIC\n");
    idle(*session, 900);
    type_text(*session, "PRINT 6*7\n");
    const int got = run_until(*session, 160, [&] { return screen_text(*session).find("42") != std::string::npos; });
    const auto text = screen_text(*session);
    INFO(text);
    CHECK(got > 0);
  }
  {
    const auto image = find_file(kTosec / "Operating Systems", "MicroBee 128 CPM v2.20", "img");
    if (!have_firmware("mbee128") || image.empty()) {
      SKIP("the 128K firmware or TOSEC CP/M image is not in tests/data/local");
    }
    auto session = boot_cpm("mbee128", image);
    type_text(*session, "BASIC\n");
    idle(*session, 900);
    type_text(*session, "PRINT 6*7\n");
    const int got = run_until(*session, 160, [&] { return screen_text(*session).find("42") != std::string::npos; });
    const auto text = screen_text(*session);
    INFO(text);
    CHECK(got > 0);
  }
}

TEST_CASE("Microbee: 56K/64K CP/M lists, runs and writes back a disk (local)", "[microbee][local]") {
  const auto disk = kMameSl / "mbee_flop/mbee_flop/56k.zip";
  if (!have_firmware("mbee56") || !std::filesystem::exists(disk)) {
    SKIP("the 56K/64K firmware or CP/M disk is not in tests/data/local");
  }
  {
    auto session = boot_cpm("mbee56", disk);
    type_text(*session, "DIR\n");
    idle(*session, 160);
    auto text = screen_text(*session);
    INFO(text);
    CHECK(text.find("SYSGEN") != std::string::npos);
    CHECK(text.find("MBASIC") != std::string::npos);
    type_text(*session, "MBASIC\n");
    idle(*session, 900);
    text = screen_text(*session);
    INFO(text);
    CHECK(text.find("BASIC-80") != std::string::npos);
  }
  {
    auto session = boot_cpm("mbee56", disk);
    type_text(*session, "SAVE 1 TEST\n");
    idle(*session, 300);
    const auto text = screen_text(*session);
    INFO(text);
    CHECK(text.find("A>") != std::string::npos);
    const auto written = session->written_media();
    REQUIRE(!written.empty());
    CHECK(written.front().extension == "dsk");
    CHECK(!written.front().image.empty());
    CHECK(written.front().image != read_file(disk));
  }
}

TEST_CASE("Microbee: a .tap file loads a real game (Vexed) (local)", "[microbee][tape][local]") {
  const auto tape = find_file(kTosec / "Games/[TAP]", "Vexed v1.11", "tap");
  if (!have_firmware("mbeeic") || tape.empty()) {
    SKIP("the Microbee 32K IC firmware or the Vexed .tap is not in tests/data/local");
  }
  auto session = boot_to_basic("mbeeic");
  insert_media(*session, "tape", tape);
  type_text(*session, "LOAD \"VEXEDB\"");
  press(*session, {"Play Tape"});
  idle(*session, 2);
  press(*session, {"Key Return"});
  const int loaded = run_until(*session, 1500, [&] {
    return bus_byte(*session, 0x0900) == 0xF3 && bus_byte(*session, 0x0901) == 0x31;
  });
  INFO("Vexed load frames " << loaded);
  REQUIRE(loaded > 0);
  const int title =
      run_until(*session, 3000, [&] { return screen_text(*session).find("Press Button") != std::string::npos; });
  const auto text = screen_text(*session);
  INFO(text);
  CHECK(title > 0);
}

TEST_CASE("Microbee: loader acceleration loads the same memory as real time (local)", "[microbee][tape][local]") {
  if (!have_firmware("mbeeic")) {
    SKIP("the Microbee 32K IC firmware is not in tests/data/local/firmware");
  }
  std::vector<std::uint8_t> program(104);
  for (std::size_t i = 0; i < program.size(); ++i) {
    program[i] = static_cast<std::uint8_t>((i * 7 + 3) & 0xFF);
  }
  const auto tape = make_tap("SYNTH1", program);
  auto load = [&](bool accelerate) {
    auto session = boot("mbeeic", {{"accelerate_loaders", accelerate ? "true" : "false"}});
    const int ready = run_until(*session, 450, [&] {
      const auto text = screen_text(*session);
      return (text.find("Basic") != std::string::npos || text.find("Ready") != std::string::npos) &&
             text.find(">") != std::string::npos;
    });
    REQUIRE(ready > 0);
    idle(*session, 20);
    session->insert_media(0, tape, "synth.tap");
    type_text(*session, "LOAD \"SYNTH1\"");
    press(*session, {"Play Tape"});
    idle(*session, 2);
    press(*session, {"Key Return"});
    const auto matches = [&] {
      for (std::size_t i = 0; i < program.size(); ++i) {
        if (bus_byte(*session, static_cast<std::uint16_t>(0x0900 + i)) != program[i]) {
          return false;
        }
      }
      return true;
    };
    const int frames = run_until(*session, accelerate ? 300 : 700, matches);
    return std::pair{frames, matches()};
  };
  const auto real = load(false);
  const auto fast = load(true);
  INFO("real " << real.first << " frames, accelerated " << fast.first << " frames");
  REQUIRE(real.first > 0);
  REQUIRE(fast.first > 0);
  CHECK(real.second);
  CHECK(fast.second);
  CHECK(fast.first < real.first);
}

TEST_CASE("Microbee: .tap parser reads its header and program", "[microbee][tape]") {
  std::vector<std::uint8_t> program(300);
  for (std::size_t i = 0; i < program.size(); ++i) {
    program[i] = static_cast<std::uint8_t>(i);
  }
  const auto tap = make_tap("UNITS1", program);
  const auto blocks = cores::microbee::read_microbee_tap(tap);
  REQUIRE(blocks.size() == 1);
  CHECK(!blocks[0].periods.empty());
  CHECK(blocks[0].periods.size() == blocks[0].levels.size());
  bool has_title = false;
  for (const auto& [kind, value] : blocks[0].info) {
    if (kind == devices::TapeInfo::Title) {
      has_title = value == "UNITS1";
    }
  }
  CHECK(has_title);
}

TEST_CASE("Microbee: a program saved on a tape loads in another machine (local)", "[microbee][tape][local]") {
  if (!have_firmware("mbeeic")) {
    SKIP("the Microbee 32K IC firmware is not in tests/data/local/firmware");
  }
  constexpr int kSaving = 600, kLoading = 1200;
  auto writer = boot_to_basic("mbeeic");
  const auto blank = writer->core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank.has_value());
  writer->insert_media(0, blank->image, "blank.csw");
  type_text(*writer, "10 PRINT 6*7\nSAVE \"SAVED\"");
  press(*writer, {"Record Tape"});
  idle(*writer, 10);
  press(*writer, {"Key Return"});
  idle(*writer, kSaving);
  press(*writer, {"Stop Tape"});
  INFO(screen_text(*writer));
  const auto written = writer->written_media();
  REQUIRE(!written.empty());
  CHECK(written.front().extension == "csw");

  auto reader = boot_to_basic("mbeeic");
  reader->insert_media(0, written.front().image, "saved.csw");
  type_text(*reader, "LOAD");
  press(*reader, {"Play Tape"});
  press(*reader, {"Key Return"});
  idle(*reader, kLoading);
  type_text(*reader, "LIST\nRUN\n");
  idle(*reader, 60);
  INFO(screen_text(*reader));
  CHECK(screen_text(*reader).find("PRINT 6*7") != std::string::npos);
  CHECK(screen_text(*reader).find("42") != std::string::npos);
}

TEST_CASE("Microbee: a 300-baud program loads and accelerates (local)", "[microbee][tape][local]") {
  if (!have_firmware("mbeeic")) {
    SKIP("the Microbee 32K IC firmware is not in tests/data/local/firmware");
  }
  std::vector<std::uint8_t> program(32);
  for (std::size_t i = 0; i < program.size(); ++i) {
    program[i] = static_cast<std::uint8_t>(0xA0 + i);
  }
  const auto tape = make_tap("SLOW01", program, 0x00);
  auto session = boot_to_basic("mbeeic");
  session->insert_media(0, tape, "slow.tap");
  type_text(*session, "LOAD \"SLOW01\"");
  press(*session, {"Play Tape"});
  idle(*session, 2);
  press(*session, {"Key Return"});
  const auto loaded = [&] {
    for (std::size_t i = 0; i < program.size(); ++i) {
      if (bus_byte(*session, static_cast<std::uint16_t>(0x0900 + i)) != program[i]) {
        return false;
      }
    }
    return true;
  };
  const int frames = run_until(*session, 300, loaded);
  INFO("300 baud load frames " << frames);
  CHECK(frames > 0);
  CHECK(loaded());
}

TEST_CASE("Microbee: WAV and CSW tape images are accepted (local)", "[microbee][tape][local]") {
  const auto wav = find_file(kTosec / "Games/[WAV]", "Stinger", "wav");
  if (!have_firmware("mbeeic") || wav.empty()) {
    SKIP("the Microbee 32K IC firmware or the Stinger WAV is not in tests/data/local");
  }
  {
    auto session = boot("mbeeic");
    insert_media(*session, "tape", wav);
    auto* deck = session->core().service<emu::TapeDeckStatus>();
    REQUIRE(deck != nullptr);
    CHECK(deck->loaded());
    CHECK(deck->length_seconds() > 10.0);
  }
  {
    std::vector<std::uint8_t> program(64, 0x55);
    auto blocks = cores::microbee::read_microbee_tap(make_tap("CSW001", program));
    const auto csw = devices::write_csw(blocks);
    auto session = boot("mbeeic");
    session->insert_media(0, csw, "synth.csw");
    auto* deck = session->core().service<emu::TapeDeckStatus>();
    REQUIRE(deck != nullptr);
    CHECK(deck->loaded());
    CHECK(deck->blocks().size() == 1);
    CHECK(deck->length_seconds() > 1.0);
  }
}

TEST_CASE("Microbee: .bee and .com quickloads run (local)", "[microbee][local]") {
  const auto bee = find_file(kTosec / "Games/[BEE]", "Cross Chase (2018-05-19)", "bee");
  const auto com_zip = kMameSl / "mbee_quik/mbee_quik/munch.zip";
  if (!have_firmware("mbeeic") || bee.empty() || !std::filesystem::exists(com_zip)) {
    SKIP("the Microbee 32K IC firmware or quickload media is not in tests/data/local");
  }
  {
    auto session = boot_to_basic("mbeeic");
    insert_media(*session, "quickload", bee);
    const int frames = run_until(*session, 500, [&] {
      const auto text = screen_text(*session);
      return text.find("Lure the enemies") != std::string::npos || text.find("CROSS CHASE") != std::string::npos;
    });
    const auto text = screen_text(*session);
    INFO(text);
    CHECK(frames > 0);
  }
  {
    auto session = boot_to_basic("mbeeic");
    insert_media(*session, "quickload", com_zip);
    const int frames = run_until(*session, 500, [&] {
      return screen_text(*session).find("speed factor") != std::string::npos;
    });
    const auto text = screen_text(*session);
    INFO(text);
    CHECK(frames > 0);
  }
}

TEST_CASE("Microbee: PAK and NET cartridges start from their files (local)", "[microbee][local]") {
  const auto carts = kMameSl / "mbee_cart/mbee_cart";
  if (!have_firmware("mbee") || !have_firmware("mbeeic") || !have_firmware("mbeepc85") ||
      !std::filesystem::exists(carts / "chess.zip")) {
    SKIP("the Microbee firmware or cartridges are not in tests/data/local");
  }
  struct Start {
    const char* model;
    const char* slot;
    const char* file;
    const char* words;
  };
  const Start start = GENERATE(
      Start{"mbee", "pak", "chess.zip", "Welcome to CHESS!"}, Start{"mbeeic", "pak", "chess.zip", "Welcome to CHESS!"},
      Start{"mbeepc85", "pak", "chess.zip", "Welcome to CHESS!"}, Start{"mbee", "net", "telcom12.zip", "TELCOM 1.2"},
      Start{"mbeeic", "net", "telcom32.zip", "TELCOM 3.2 "}, Start{"mbeepc85", "net", "telcom32.zip", "TELCOM 3.2 "},
      Start{"mbeepc85", "net", "dinmicro.zip", "DINAMICRO"});
  INFO(start.model << " " << start.file);
  auto session = boot(start.model);
  auto* bay = session->core().service<emu::MediaBay>();
  const auto slots = bay->slots();
  const auto slot =
      static_cast<std::size_t>(std::ranges::find(slots, std::string_view(start.slot),
                                                 [](const emu::MediaSlot& s) { return std::string_view(s.id); }) -
                               slots.begin());
  const auto files = host::read_media_files(carts / start.file, *bay, slot);
  REQUIRE(files.size() == 1);
  session->insert_media(slot, files[0].data, files[0].name);
  const auto* factory = cores::find_core("microbee");
  const auto script = host::loading_script(*factory, session->sync_settings(), files[0].name, files[0].data);
  REQUIRE_FALSE(script.empty());
  host::Typist typist(session->core(), "microbee");
  typist.type(script);
  const auto run = [&](int frames) {
    for (int frame = 0; frame < frames; ++frame) {
      auto input = session->make_input();
      typist.fill(input);
      session->run_frame(input);
    }
  };
  run(300);
  const auto state = session->save_state();
  run(200);
  const auto text = screen_text(*session);
  INFO(text);
  CHECK(text.find(start.words) != std::string::npos);

  // the state brings the cartridge back into a machine that it was taken out of
  session->select_media(slot, std::nullopt);
  CHECK_FALSE(bay->current(slot).has_value());
  session->load_state(state);
  CHECK(bay->current(slot).has_value());
  idle(*session, 200);
  CHECK(screen_text(*session).find(start.words) != std::string::npos);
}

TEST_CASE("Microbee: a .bin quickload loads at 0900 hex (local)", "[microbee][local]") {
  if (!have_firmware("mbeeic")) {
    SKIP("the Microbee 32K IC firmware is not in tests/data/local");
  }
  auto session = boot_to_basic("mbeeic");
  const auto& slots = session->core().service<emu::MediaBay>()->slots();
  const auto slot = std::ranges::find(slots, std::string("quickload"), &emu::MediaSlot::id);
  REQUIRE(slot != slots.end());
  session->insert_media(static_cast<std::size_t>(slot - slots.begin()), std::vector<std::uint8_t>{0x76, 0x23, 0x45},
                        "test.bin");
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  // it waits until the machine has been on for 120 frames
  CHECK(run_until(*session, 130, [&] { return bus->peek(0x0900) == 0x76; }) > 0);
  CHECK(bus->peek(0x0901) == 0x23);
  CHECK(bus->peek(0x0902) == 0x45);
}

TEST_CASE("Microbee: the speaker gives the frame's audio at 48 kHz (local)", "[microbee][local]") {
  if (!have_firmware("mbee")) {
    SKIP("the Microbee firmware is not in tests/data/local/firmware");
  }
  auto session = boot("mbee");
  const auto input = session->make_input();
  std::uint64_t samples = 0;
  for (int frame = 0; frame < 600; ++frame) {
    session->run_frame(input);
    samples += session->core().audio().frames();
  }
  const auto rate = session->core().refresh_rate();
  const double expected = 600.0 * 48000.0 * static_cast<double>(rate.den) / static_cast<double>(rate.num);
  INFO("samples " << samples << " expected " << expected);
  CHECK(std::fabs(static_cast<double>(samples) - expected) < 1200.0);
}

TEST_CASE("Microbee: a run is deterministic and a savestate halfway replays it (local)", "[microbee][local]") {
  if (!have_firmware("mbee")) {
    SKIP("the Microbee firmware is not in tests/data/local/firmware");
  }
  auto a = boot("mbee");
  idle(*a, 150);
  const auto state = a->save_state();
  const auto text_before = screen_text(*a);
  idle(*a, 150);
  const auto expected = a->digest();

  auto b = boot("mbee");
  idle(*b, 300);
  CHECK(b->digest() == expected);

  auto c = boot("mbee");
  c->load_state(state);
  CHECK(screen_text(*c) == text_before);
  idle(*c, 150);
  CHECK(c->digest() == expected);
  CHECK(c->core().counters().frame == 300);
}

TEST_CASE("Microbee: the debug services answer (local)", "[microbee][local]") {
  if (!have_firmware("mbee")) {
    SKIP("the Microbee firmware is not in tests/data/local/firmware");
  }
  auto session = boot("mbee");
  idle(*session, 60);
  auto* debug = session->core().service<emu::Debuggable>();
  REQUIRE(debug != nullptr);
  const auto regs = debug->registers();
  bool has_pc = false;
  for (const auto& reg : regs) {
    if (reg.name == "PC") {
      has_pc = true;
    }
  }
  CHECK(has_pc);
  auto* disassembler = session->core().service<emu::Disassembler>();
  REQUIRE(disassembler != nullptr);
  CHECK(disassembler->cpu_name() == "Z80");
  CHECK(disassembler->pc_register() == "PC");
  const auto instruction = disassembler->disassemble(0x8000);
  CHECK(instruction.length >= 1);
  CHECK(!instruction.text.empty());
  auto* domains = session->core().service<emu::MemoryDomains>();
  REQUIRE(domains != nullptr);
  CHECK(domains->find("System Bus") != nullptr);
  CHECK(domains->find("RAM") != nullptr);
  CHECK(domains->find("VRAM") != nullptr);
}
