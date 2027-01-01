// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sega SC-3000 core: the four models' frame rates, SC-3000 BASIC (a cartridge) answering a typed line on the
// NTSC and PAL machines, determinism and savestates, the cartridge boards and RAM, the keyboard and joysticks,
// the .bit/WAV/CSW tapes and the SG-1000 games.

#include "cores/registry.h"
#include "cores/sc3000/cartridge.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <miniz.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kCarts = kLocal / "sc3000/mame-sl/sc3000_cart/sc3000_cart";
const std::filesystem::path kGames = kLocal / "sc3000/mame-sl/sg1000/sg1000";
const std::filesystem::path kTapes = kLocal / "sc3000/mame-sl/sc3000_cass/sc3000_cass";

std::unique_ptr<host::Session> boot(const std::string& model = "SC-3000",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("sc3000");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", {});
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// One file out of a zip by a substring of its name; skips if the zip or the entry is not there.
std::vector<std::uint8_t> read_zip(const std::filesystem::path& zip_path, const std::string& want) {
  if (!std::filesystem::exists(zip_path)) {
    SKIP("The local file " << zip_path.string() << " is absent");
  }
  auto bytes = read_file(zip_path);
  mz_zip_archive archive{};
  REQUIRE(mz_zip_reader_init_mem(&archive, bytes.data(), bytes.size(), 0));
  int found = -1;
  const auto count = mz_zip_reader_get_num_files(&archive);
  for (mz_uint i = 0; i < count; ++i) {
    mz_zip_archive_file_stat stat{};
    REQUIRE(mz_zip_reader_file_stat(&archive, static_cast<mz_uint>(i), &stat));
    if (stat.m_is_directory) {
      continue;
    }
    if (std::string(stat.m_filename).find(want) != std::string::npos) {
      found = static_cast<int>(i);
      break;
    }
  }
  if (found < 0) {
    mz_zip_reader_end(&archive);
    SKIP("The entry " << want << " is not in " << zip_path.string());
  }
  mz_zip_archive_file_stat stat{};
  REQUIRE(mz_zip_reader_file_stat(&archive, static_cast<mz_uint>(found), &stat));
  REQUIRE(stat.m_uncomp_size <= 8 * 1024 * 1024);
  std::vector<std::uint8_t> data(static_cast<std::size_t>(stat.m_uncomp_size));
  const bool ok = mz_zip_reader_extract_to_mem(&archive, static_cast<mz_uint>(found), data.data(), data.size(), 0) != 0;
  mz_zip_reader_end(&archive);
  REQUIRE(ok);
  return data;
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

emu::MemoryDomain* domain(host::Session& s, std::string_view name) {
  for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
    if (d->name() == name) {
      return d;
    }
  }
  return nullptr;
}

// The screen's text as the VDP shows it: its name table (register 2), 24 rows of 40 in the text mode or of 32
// in the others, each row padded to 40.
std::string screen_text(host::Session& s) {
  auto* vram = domain(s, "VRAM");
  auto* regs = domain(s, "VDP Registers");
  REQUIRE(vram != nullptr);
  REQUIRE(regs != nullptr);
  const bool text_mode = (regs->peek(1) & 0x10) != 0;
  const std::uint64_t base = static_cast<std::uint64_t>(regs->peek(2) & 0x0F) << 10;
  const std::uint64_t width = text_mode ? 40 : 32;
  std::string out;
  for (std::uint64_t row = 0; row < 24; ++row) {
    for (std::uint64_t col = 0; col < 40; ++col) {
      const auto c = col < width ? vram->peek((base + row * width + col) & 0x3FFF) : ' ';
      out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '.';
    }
  }
  return out;
}

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 3) {
  auto in = s.make_input();
  for (const auto& n : names) {
    if (n == "Key Shift" || n == "Key Ctrl" || n == "Key Graph" || n == "Key Func") {
      in.set_pressed(*s.controller().find_button(n), true);
    }
  }
  s.run_frame(in);
  for (const auto& n : names) {
    in.set_pressed(*s.controller().find_button(n), true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 3);
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    switch (c) {
    case '\n':
      press(s, {"Key Return"});
      break;
    case ' ':
      press(s, {"Key Space"});
      break;
    case '*':
      press(s, {"Key Shift", "Key Colon"});
      break;
    case '\'':
      press(s, {"Key Shift", "Key 7"});
      break;
    case '"':
      press(s, {"Key Shift", "Key 2"});
      break;
    case ':':
      press(s, {"Key Shift", "Key Semicolon"});
      break;
    case ',':
      press(s, {"Key Comma"});
      break;
    case '.':
      press(s, {"Key Period"});
      break;
    case '-':
      press(s, {"Key Minus"});
      break;
    case '/':
      press(s, {"Key Slash"});
      break;
    default:
      press(s, {std::string("Key ") + c});
      break;
    }
  }
}

// The frame from which BASIC waits for keys (its prompt "Ready" or "Ok"), or -1.
int frames_to_ready(host::Session& s, int limit) {
  const auto idle = s.make_input();
  for (int frame = 0; frame < limit; ++frame) {
    s.run_frame(idle);
    const auto text = screen_text(s);
    if (text.find("Ready") != std::string::npos || text.find("Ok") != std::string::npos) {
      return frame;
    }
  }
  return -1;
}

int non_backdrop(host::Session& s) {
  const auto v = s.core().video();
  const auto backdrop = v.row(0)[0];
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += p != backdrop;
    }
  }
  return n;
}

} // namespace

TEST_CASE("SC-3000: the frame rate follows the model's video standard", "[sc3000]") {
  auto ntsc = boot("SC-3000");
  auto pal = boot("SC-3000PAL");
  auto console_ntsc = boot("SG-1000");
  auto sc3000_ntsc = ntsc->core().refresh_rate();
  auto sc3000_pal = pal->core().refresh_rate();
  auto sg_ntsc = console_ntsc->core().refresh_rate();
  const auto hz = [](const Rational& r) { return static_cast<double>(r.num) / static_cast<double>(r.den); };
  CHECK(hz(sc3000_ntsc) > 59.9);
  CHECK(hz(sc3000_ntsc) < 60.0);
  CHECK(hz(sc3000_pal) > 50.0);
  CHECK(hz(sc3000_pal) < 50.3);
  CHECK(hz(sg_ntsc) > 59.9);
  CHECK(hz(sg_ntsc) < 60.0);
}

// SC-3000 BASIC Level III is a cartridge: it boots to "Ready" and answers PRINT 6*7 with 42, typed through the
// machine's own keyboard buttons, on both the NTSC and PAL machines.
TEST_CASE("SC-3000: BASIC answers a typed line on both models (local)", "[sc3000][local]") {
  const auto basic = read_zip(kCarts / "basic3.zip", "basic3.bin");
  for (const char* model : {"SC-3000", "SC-3000PAL"}) {
    DYNAMIC_SECTION(model) {
      auto s = boot(model);
      s->insert_media(0, basic, "basic3.bin");
      const int frame = frames_to_ready(*s, 600);
      INFO(screen_text(*s));
      REQUIRE(frame > 0);
      type(*s, "PRINT 6*7\n");
      run(*s, 10);
      INFO(screen_text(*s));
      CHECK(screen_text(*s).find("42") != std::string::npos);
    }
  }
}

namespace {

// A recorded CSW written back as an SC-3000 .bit file: each 1200 Hz cycle is a '0', two 2400 Hz cycles a '1',
// long silences are spaces. BASIC's SAVE writes a 2400 Hz leader before each block.
std::vector<std::uint8_t> bit_tape_from_csw(const std::vector<std::uint8_t>& csw) {
  const auto blocks = devices::read_csw(csw);
  const auto runs = devices::tape_signal(blocks);
  const double kBit = 3'500'000.0 / 1200.0;
  std::string bit;
  const auto spaces = [&](double gap) {
    const int n = static_cast<int>(std::llround(std::max(0.0, gap) / kBit));
    if (n > 0) {
      bit.append(static_cast<std::size_t>(n), ' ');
    }
  };
  std::size_t i = 0;
  while (i < runs.size()) {
    const double t = static_cast<double>(runs[i].tstates);
    if (t > 4000.0) {
      spaces(t); // silence
      ++i;
      continue;
    }
    const double next = i + 1 < runs.size() ? static_cast<double>(runs[i + 1].tstates) : 0.0;
    if (t >= 1100.0 && next < 1100.0) {
      // A leader's first high pulse (two half-cycles merged): find the block's data (its first 0 bit's two
      // long half-cycles) and write the leader as 2400 Hz '1's.
      std::size_t data = runs.size();
      for (std::size_t k = i; k + 1 < runs.size(); ++k) {
        if (runs[k].tstates >= 1100 && runs[k + 1].tstates >= 1100) {
          data = k;
          break;
        }
      }
      if (data == runs.size()) {
        break;
      }
      double leader = 0.0;
      for (std::size_t k = i; k < data; ++k) {
        leader += static_cast<double>(runs[k].tstates);
      }
      const int leaders = static_cast<int>(std::llround(leader / kBit));
      if (leaders > 0) {
        bit.append(static_cast<std::size_t>(leaders), '1');
      }
      i = data;
      continue;
    }
    if (t >= 1100.0) {
      bit.push_back('0');
      i += 2;
    } else {
      if (i + 3 >= runs.size()) {
        break;
      }
      bit.push_back('1');
      i += 4;
    }
  }
  return {bit.begin(), bit.end()};
}

} // namespace

TEST_CASE("SC-3000: BASIC SAVE records to tape and LOAD reads it back (local)", "[sc3000][tape][local]") {
  if (!std::filesystem::exists(kCarts / "basic3.zip")) {
    SKIP("needs the local BASIC cartridge");
  }
  auto source = boot("SC-3000");
  source->insert_media(0, read_zip(kCarts / "basic3.zip", "basic3.bin"), "basic3.bin");
  REQUIRE(frames_to_ready(*source, 900) > 0);
  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE((deck != nullptr && bay != nullptr));
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.csw");
  type(*source, "10 PRINT 42\n");
  press(*source, {"Record Tape"});
  CHECK(deck->tape_recording());
  type(*source, "SAVE \"TEST\"\n");
  int frames = 0;
  while (frames < 2500) {
    run(*source, 1);
    ++frames;
    if (screen_text(*source).find("Saving end") != std::string::npos) {
      break;
    }
  }
  INFO("save frames " << frames);
  REQUIRE(screen_text(*source).find("Saving end") != std::string::npos);
  press(*source, {"Stop Tape"});
  CHECK_FALSE(deck->tape_recording());
  const auto recorded = bay->written(deck->media_slot(), 0);
  REQUIRE(recorded.has_value());
  CHECK(recorded->extension == "csw");
  CHECK_FALSE(recorded->image.empty());

  auto target = boot("SC-3000");
  target->insert_media(0, read_zip(kCarts / "basic3.zip", "basic3.bin"), "basic3.bin");
  REQUIRE(frames_to_ready(*target, 900) > 0);
  target->insert_media(1, recorded->image, "save.csw");
  type(*target, "LOAD \"TEST\"\n");
  press(*target, {"Play Tape"}, 3);
  auto* target_deck = target->core().service<emu::TapeDeckStatus>();
  REQUIRE(target_deck != nullptr);
  frames = 0;
  while (frames < 400 && screen_text(*target).find("Loading end") == std::string::npos) {
    run(*target, 1);
    ++frames;
  }
  INFO(screen_text(*target));
  REQUIRE(screen_text(*target).find("Loading end") != std::string::npos);
  type(*target, "RUN\n");
  run(*target, 10);
  INFO(screen_text(*target));
  CHECK(screen_text(*target).find("42") != std::string::npos);

  // The same recording written as a .bit file loads too.
  const auto bit = bit_tape_from_csw(recorded->image);
  auto bit_target = boot("SC-3000");
  bit_target->insert_media(0, read_zip(kCarts / "basic3.zip", "basic3.bin"), "basic3.bin");
  REQUIRE(frames_to_ready(*bit_target, 900) > 0);
  bit_target->insert_media(1, bit, "save.bit");
  type(*bit_target, "LOAD \"TEST\"\n");
  press(*bit_target, {"Play Tape"}, 3);
  frames = 0;
  while (frames < 2000 && screen_text(*bit_target).find("Loading end") == std::string::npos) {
    run(*bit_target, 1);
    ++frames;
  }
  INFO("bit load frames " << frames);
  INFO(screen_text(*bit_target));
  REQUIRE(screen_text(*bit_target).find("Loading end") != std::string::npos);
  type(*bit_target, "RUN\n");
  run(*bit_target, 10);
  INFO(screen_text(*bit_target));
  CHECK(screen_text(*bit_target).find("42") != std::string::npos);
}

TEST_CASE("SC-3000: the SF-7000 boots Disk BASIC (local)", "[sc3000][local][disk]") {
  host::FirmwareManager fw(kLocal / "firmware", {});
  bool have_ipl = false;
  for (const auto& r : cores::find_core("sc3000")->firmware()) {
    if (r.id == "sc3000.sf7000" && fw.resolve(r).found()) {
      have_ipl = true;
    }
  }
  if (!have_ipl || !std::filesystem::exists(kLocal / "sc3000/mame-sl/sf7000/sf7000/basic.zip")) {
    SKIP("needs the local SF-7000 IPL and Disk BASIC disk");
  }
  const auto disk = read_zip(kLocal / "sc3000/mame-sl/sf7000/sf7000/basic.zip", "basic11");
  auto s = boot("SC-3000", {{"sf7000", "true"}});
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t slot = bay->slots().size();
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == "disk") {
      slot = i;
    }
  }
  REQUIRE(slot < bay->slots().size());
  s->insert_media(slot, disk, "basic11.sf7");
  auto* drives = s->core().service<emu::DriveActivity>();
  REQUIRE(drives != nullptr);
  CHECK(drives->drives().size() == 1);
  CHECK(drives->drives()[0].kind == "3inch");
  CHECK(drives->drives()[0].disk);
  auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  const auto report = info->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->cylinders == 40);
  CHECK(report->sides == 1);
  CHECK(report->layout == "16 sectors of 256 bytes");
  CHECK(bay->write_protected(slot) == false);
  CHECK(bay->set_write_protected(slot, true));
  CHECK(bay->write_protected(slot) == true);
  CHECK(bay->set_write_protected(slot, false));
  CHECK_FALSE(bay->written(slot, 0).has_value());
  int ready = -1;
  for (int frame = 0; frame < 4000; ++frame) {
    run(*s, 1);
    const auto text = screen_text(*s);
    if (text.find("Ready") != std::string::npos || text.find("Ok") != std::string::npos) {
      ready = frame;
      break;
    }
  }
  INFO(screen_text(*s));
  REQUIRE(ready > 0);
  type(*s, "PRINT 6*7\n");
  run(*s, 10);
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("42") != std::string::npos);

  auto* printer = s->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  type(*s, "LPRINT \"HELLO\"");
  std::string paper;
  for (int frame = 0; frame < 300; ++frame) {
    auto input = s->make_input();
    input.set_pressed(*s->controller().find_button("Key Return"), frame < 4);
    s->run_frame(input);
    const auto printed = printer->printed();
    paper.append(printed.begin(), printed.end());
  }
  INFO(screen_text(*s));
  CHECK(paper == "HELLO\r");
}

TEST_CASE("SC-3000: SF-7000 Disk BASIC saves a program and loads it back (local)", "[sc3000][local][disk]") {
  host::FirmwareManager fw(kLocal / "firmware", {});
  bool have_ipl = false;
  for (const auto& r : cores::find_core("sc3000")->firmware()) {
    if (r.id == "sc3000.sf7000" && fw.resolve(r).found()) {
      have_ipl = true;
    }
  }
  if (!have_ipl || !std::filesystem::exists(kLocal / "sc3000/mame-sl/sf7000/sf7000/basic.zip")) {
    SKIP("needs the local SF-7000 IPL and Disk BASIC disk");
  }
  const auto disk = read_zip(kLocal / "sc3000/mame-sl/sf7000/sf7000/basic.zip", "basic11");

  auto source = boot("SC-3000", {{"sf7000", "true"}});
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t slot = bay->slots().size();
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == "disk") {
      slot = i;
    }
  }
  REQUIRE(slot < bay->slots().size());
  source->insert_media(slot, disk, "basic11.sf7");
  int ready = -1;
  for (int frame = 0; frame < 4000; ++frame) {
    run(*source, 1);
    const auto text = screen_text(*source);
    if (text.find("Ready") != std::string::npos || text.find("Ok") != std::string::npos) {
      ready = frame;
      break;
    }
  }
  REQUIRE(ready > 0);

  type(*source, "10 PRINT 42\n");
  run(*source, 20);
  type(*source, "SAVE \"T\"\n");
  run(*source, 600);
  const auto written = bay->written(slot, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "sf7");
  CHECK(written->image != disk);

  auto destination = boot("SC-3000", {{"sf7000", "true"}});
  auto* destination_bay = destination->core().service<emu::MediaBay>();
  REQUIRE(destination_bay != nullptr);
  destination->insert_media(slot, written->image, "saved.sf7");
  ready = -1;
  for (int frame = 0; frame < 4000; ++frame) {
    run(*destination, 1);
    const auto text = screen_text(*destination);
    if (text.find("Ready") != std::string::npos || text.find("Ok") != std::string::npos) {
      ready = frame;
      break;
    }
  }
  REQUIRE(ready > 0);
  type(*destination, "LOAD \"T\"\n");
  run(*destination, 600);
  type(*destination, "RUN\n");
  run(*destination, 100);
  INFO(screen_text(*destination));
  CHECK(screen_text(*destination).find("42") != std::string::npos);
}

TEST_CASE("SC-3000: BASIC Level II answers a typed line too (local)", "[sc3000][local]") {
  const auto basic2 = read_zip(kCarts / "basic3.zip", "basic2/basic2.bin");
  auto s = boot("SC-3000");
  s->insert_media(0, basic2, "basic2.bin");
  const int frame = frames_to_ready(*s, 900);
  INFO(screen_text(*s));
  REQUIRE(frame > 0);
  type(*s, "PRINT 6*7\n");
  run(*s, 10);
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("42") != std::string::npos);
}

TEST_CASE("SC-3000: every model runs the SG-1000 game cartridges (local)", "[sc3000][local]") {
  const auto garden = read_zip(kGames / "girlgard.zip", "girl's garden (japan)");
  for (const char* model : {"SC-3000", "SC-3000PAL", "SG-1000", "SG-1000II"}) {
    DYNAMIC_SECTION(model) {
      auto s = boot(model);
      s->insert_media(0, garden, "garden.bin");
      int drawn = 0;
      for (int i = 0; i < 5; ++i) {
        run(*s, 100);
        drawn = std::max(drawn, non_backdrop(*s));
      }
      INFO("drawn " << drawn);
      CHECK(drawn > 5000);
    }
  }
}

TEST_CASE("SC-3000: Othello and Terebi Oekaki cartridges boot (local)", "[sc3000][local]") {
  {
    auto s = boot("SC-3000");
    s->insert_media(0, read_zip(kGames / "othello.zip", "othello (japan)"), "othello.bin");
    run(*s, 400);
    CHECK(non_backdrop(*s) > 100);
    const auto report = s->core().service<emu::CartridgeInfo>()->cartridge_report();
    REQUIRE(report.has_value());
    CHECK(report->type.find("Othello") != std::string::npos);
  }
  {
    auto s = boot("SC-3000");
    s->insert_media(0, read_zip(kGames / "terebioe.zip", "terebi oekaki (japan)"), "terebi.bin");
    run(*s, 500);
    CHECK(non_backdrop(*s) > 100);
    const auto report = s->core().service<emu::CartridgeInfo>()->cartridge_report();
    REQUIRE(report.has_value());
    CHECK(report->type.find("Terebi") != std::string::npos);
  }
}

TEST_CASE("SC-3000: the keyboard's rows and controls match the machine", "[sc3000]") {
  {
    auto s = boot("SC-3000");
    const auto* osk = s->core().service<emu::OnScreenKeyboard>();
    REQUIRE(osk != nullptr);
    const auto rows = osk->keyboard_layout();
    REQUIRE(rows.size() == 5);
    CHECK(rows[0].keys.size() == 15);
    CHECK(rows[0].keys.front().control == "Key 1");
    CHECK(rows[0].keys[1].control == "Key 2");
    CHECK(rows[0].keys[13].control == "Key Break");
    CHECK(rows[0].keys.back().control == "Key Reset");
    CHECK(rows[1].keys.front().control == "Key Q");
    CHECK(rows[2].keys.front().control == "Key A");
    CHECK(rows[3].keys.front().control == "Key Shift");
    CHECK(rows[3].keys.front().width > 1.0f);
    float space = 0.0f;
    float ret = 0.0f;
    for (const auto& k : rows[4].keys) {
      if (k.control == "Key Space") {
        space = k.width;
        CHECK(k.legends.size() >= 1);
      }
      if (k.control == "Key Return") {
        ret = k.width;
      }
    }
    CHECK(space > 2.0f);
    CHECK(ret > 1.0f);
    for (const char* c : {"Key 1", "Key Q", "Key A", "Key Z", "Key Shift", "Key Space", "Key Return", "Key Up",
                          "P1 Up", "P2 B2"}) {
      CHECK(s->controller().find_button(c).has_value());
    }
    for (const auto& row : rows) {
      for (const auto& k : row.keys) {
        if (!k.control.empty()) {
          CHECK(s->controller().find_button(k.control).has_value());
        }
      }
    }
  }
  for (const char* model : {"SG-1000", "SG-1000II"}) {
    DYNAMIC_SECTION(model) {
      auto s = boot(model);
      CHECK(s->core().service<emu::OnScreenKeyboard>() == nullptr);
      CHECK(s->core().service<emu::TapeDeckStatus>() == nullptr);
      CHECK(!s->controller().find_button("Key A").has_value());
      CHECK(s->controller().find_button("P1 Up").has_value());
      CHECK(s->controller().find_button("P2 B2").has_value());
      bool has_tape = false;
      for (const auto& slot : s->core().service<emu::MediaBay>()->slots()) {
        has_tape = has_tape || slot.id == "tape";
      }
      CHECK_FALSE(has_tape);
    }
  }
}

namespace {

// A cartridge image of `size` bytes with the given Z80 code at &0000; the rest reads &FF.
std::vector<std::uint8_t> cart_with(const std::vector<std::uint8_t>& code, std::size_t size = 0x2000) {
  std::vector<std::uint8_t> rom(size, 0xFF);
  std::copy(code.begin(), code.end(), rom.begin());
  return rom;
}

// A tiny cartridge: text mode on, the pattern table filled with blocks, one SN76489 tone at full volume, and a
// loop that increments &C000 and writes it to the name table (so the picture, sound and RAM all change).
std::vector<std::uint8_t> activity_rom() {
  return {0xF3, 0xED, 0x56, 0x31, 0xFF, 0xC7, 0x3E, 0x00, 0xD3, 0xBF, 0x3E, 0x80, 0xD3, 0xBF, 0x3E, 0xD0,
          0xD3, 0xBF, 0x3E, 0x81, 0xD3, 0xBF, 0x3E, 0x02, 0xD3, 0xBF, 0x3E, 0x82, 0xD3, 0xBF, 0x3E, 0x00,
          0xD3, 0xBF, 0x3E, 0x83, 0xD3, 0xBF, 0x3E, 0x00, 0xD3, 0xBF, 0x3E, 0x84, 0xD3, 0xBF, 0x3E, 0x00,
          0xD3, 0xBF, 0x3E, 0x85, 0xD3, 0xBF, 0x3E, 0x00, 0xD3, 0xBF, 0x3E, 0x86, 0xD3, 0xBF, 0x3E, 0x13,
          0xD3, 0xBF, 0x3E, 0x87, 0xD3, 0xBF, 0x3E, 0x00, 0xD3, 0xBF, 0x3E, 0x40, 0xD3, 0xBF, 0x21, 0x00,
          0x08, 0x3E, 0xFF, 0xD3, 0xBE, 0x2B, 0x7C, 0xB5, 0x20, 0xF7, 0x3E, 0x80, 0xD3, 0x7F, 0x3E, 0x10,
          0xD3, 0x7F, 0x3E, 0x90, 0xD3, 0x7F, 0x3E, 0x00, 0xD3, 0xBF, 0x3E, 0x48, 0xD3, 0xBF, 0x3A, 0x00,
          0xC0, 0x3C, 0x32, 0x00, 0xC0, 0xD3, 0xBE, 0xC3, 0x66, 0x00};
}

// A tiny cartridge that selects joystick reading (PPI row 7; the consoles' writes are ignored) and copies ports
// &DC and &DD to &C000 and &C001 every loop.
std::vector<std::uint8_t> joystick_rom() {
  return {0xF3, 0x3E, 0x92, 0xD3, 0xDF, 0x3E, 0x07, 0xD3, 0xDE, 0xDB, 0xDC, 0x32, 0x00, 0xC0,
          0xDB, 0xDD, 0x32, 0x01, 0xC0, 0xC3, 0x09, 0x00};
}

} // namespace

TEST_CASE("SC-3000: a run is deterministic and a savestate halfway replays it", "[sc3000]") {
  auto make = [] {
    auto s = boot("SC-3000");
    s->insert_media(0, cart_with(activity_rom()), "activity.bin");
    return s;
  };
  auto a = make();
  run(*a, 150);
  const auto state = a->save_state();
  run(*a, 150);
  const auto expected = a->digest();

  auto b = make();
  run(*b, 300);
  CHECK(b->digest() == expected);

  auto c = make();
  c->load_state(state);
  run(*c, 150);
  CHECK(c->digest() == expected);
  CHECK(c->core().counters().frame == 300);
}

TEST_CASE("SC-3000: a state round-trips through a fresh machine", "[sc3000]") {
  auto a = boot("SC-3000");
  a->insert_media(0, cart_with(activity_rom()), "activity.bin");
  run(*a, 100);
  const auto state = a->save_state();
  auto b = boot("SC-3000");
  b->insert_media(0, cart_with(activity_rom()), "activity.bin");
  run(*b, 5);
  b->load_state(state);
  CHECK(a->save_state() == state);
  CHECK(b->save_state() == state);
  run(*a, 40);
  run(*b, 40);
  CHECK(a->digest() == b->digest());
}

TEST_CASE("SC-3000: the picture has the machine's border and the right aspect", "[sc3000]") {
  auto ntsc = boot("SC-3000");
  ntsc->insert_media(0, cart_with(activity_rom()), "activity.bin");
  run(*ntsc, 40);
  const auto n = ntsc->core().video();
  CHECK(n.width == 284);
  CHECK(n.height == 27 + 192 + 24);
  CHECK(n.pitch == 284);
  CHECK(std::abs(static_cast<double>(n.virtual_width) / n.virtual_height - 4.0 / 3.0) < 0.01);
  CHECK(non_backdrop(*ntsc) > 100);
  // the border is the backdrop colour, not a crop
  CHECK(n.row(0)[0] == n.row(n.height / 2)[0]);

  auto pal = boot("SC-3000PAL");
  pal->insert_media(0, cart_with(activity_rom()), "activity.bin");
  run(*pal, 40);
  const auto p = pal->core().video();
  CHECK(p.width == 284);
  CHECK(p.height == 51 + 192 + 51);
  CHECK(std::abs(static_cast<double>(p.virtual_width) / p.virtual_height - 4.0 / 3.0) < 0.01);
}

TEST_CASE("SC-3000: video and sound are produced at the machine's rate", "[sc3000]") {
  auto s = boot("SC-3000");
  s->insert_media(0, cart_with(activity_rom()), "activity.bin");
  auto* log = s->core().service<emu::SoundChipLog>();
  REQUIRE(log != nullptr);
  log->set_chip_logging(true);
  bool logged = false;
  for (int i = 0; i < 6 && !logged; ++i) {
    run(*s, 1);
    logged = !log->chip_writes().empty();
  }
  CHECK(logged);
  CHECK(log->sound_chips().size() == 1);
  CHECK(log->sound_chips()[0].kind == emu::SoundChipLog::Kind::Sn76489);
  CHECK(log->sound_chips()[0].clock == 3'579'545);
  run(*s, 23);
  int min_sample = 32767, max_sample = -32768;
  const auto audio = s->core().audio();
  CHECK(audio.frames() >= 790); // 48000 / 59.92
  CHECK(audio.frames() <= 810);
  for (const auto v : audio.samples) {
    min_sample = std::min(min_sample, static_cast<int>(v));
    max_sample = std::max(max_sample, static_cast<int>(v));
  }
  CHECK(max_sample - min_sample > 1000);
}

TEST_CASE("SC-3000: both joysticks are read on every model", "[sc3000]") {
  for (const char* model : {"SC-3000", "SC-3000PAL", "SG-1000", "SG-1000II"}) {
    DYNAMIC_SECTION(model) {
      auto s = boot(model);
      s->insert_media(0, cart_with(joystick_rom()), "joystick.bin");
      auto in = s->make_input();
      in.set_pressed(*s->core().controller().find_button("P1 Up"), true);
      in.set_pressed(*s->core().controller().find_button("P1 B1"), true);
      in.set_pressed(*s->core().controller().find_button("P2 Down"), true);
      in.set_pressed(*s->core().controller().find_button("P2 Right"), true);
      for (int i = 0; i < 6; ++i) {
        s->run_frame(in);
      }
      auto* ram = domain(*s, "RAM");
      REQUIRE(ram != nullptr);
      CHECK(ram->peek(0) == 0x6E);
      const bool keyboard = std::string(model).starts_with("SC-3000");
      CHECK(ram->peek(1) == (keyboard ? 0x7D : 0xFD));
    }
  }
}

TEST_CASE("SC-3000: cartridge boards map their ROM and RAM", "[sc3000]") {
  using cores::sc3000::Cartridge;
  using cores::sc3000::guess_mapper;
  using cores::sc3000::Mapper;
  {
    std::vector<std::uint8_t> image(0x8000, 0xAA);
    image[0] = 0xC3; image[1] = 0x00; image[2] = 0x68; // BASIC Level III's reset JP
    CHECK(guess_mapper(image) == Mapper::BasicL3);
    Cartridge c;
    c.load(image, "basic3", Mapper::BasicL3);
    CHECK(c.read_low(0x6800) == 0xAA);
    CHECK(c.ram().size() == 0x8000);
    CHECK(c.maps_upper_ram());
    c.write_low(0x8000, 0x55);
    CHECK(c.read_low(0x8000) == 0x55);
    c.write_upper(0xFFFF, 0x33);
    CHECK(c.read_upper(0xFFFF) == 0x33);
  }
  {
    std::vector<std::uint8_t> image(0x8000, 0);
    image[0] = 0xC3; image[1] = 0x75; image[2] = 0x00;
    CHECK(guess_mapper(image) == Mapper::MusicEditor);
    Cartridge c;
    c.load(image, "music", Mapper::MusicEditor);
    CHECK(c.ram().size() == 0x8000);
  }
  {
    Cartridge c;
    c.load({}, "ram4", Mapper::Ram4K);
    c.write_low(0x8000, 0x12);
    c.write_low(0x9000, 0x34);
    CHECK(c.read_low(0x8000) == 0x12);
    CHECK(c.read_low(0x8FFF) == 0);
    CHECK(c.read_low(0x9000) == 0xFF);
    CHECK_FALSE(c.maps_upper_ram());
    c.load({}, "ram8", Mapper::Ram8K);
    c.write_low(0x9FFF, 0x56);
    CHECK(c.read_low(0x9FFF) == 0x56);
    CHECK(c.read_low(0xA000) == 0xFF);
    c.load({}, "ram32", Mapper::Ram32K);
    CHECK(c.maps_upper_ram());
    c.write_upper(0xC000, 0x78);
    CHECK(c.read_upper(0xC000) == 0x78);
    CHECK(c.read_low(0xBFFF) == 0);
  }
  {
    std::vector<std::uint8_t> image(0x8000, 0);
    image[0] = 0xF3; image[1] = 0xED; image[2] = 0x56; image[3] = 0xC3; image[4] = 0x68; image[5] = 0;
    image[0x6800] = 0xCD; image[0x6801] = 0x00; image[0x6802] = 0x6A;
    CHECK(guess_mapper(image) == Mapper::Othello);
    Cartridge c;
    c.load(image, "othello", Mapper::Othello);
    c.write_low(0x8000, 0x9A);
    CHECK(c.read_low(0x8000) == 0x9A);
    CHECK(c.read_low(0xC000) == 0xFF);
    CHECK_FALSE(c.maps_upper_ram());
  }
  {
    std::vector<std::uint8_t> image(0x2000, 0);
    image[0] = 0xF3; image[1] = 0xED; image[2] = 0x56; image[3] = 0x31; image[4] = 0xFF; image[5] = 0xC3;
    image[6] = 0xCD; image[7] = 0x0D; image[8] = 0x02; image[9] = 0xC3; image[10] = 0x68; image[11] = 0x00;
    CHECK(guess_mapper(image) == Mapper::TerebiOekaki);
    Cartridge c;
    c.load(image, "terebi", Mapper::TerebiOekaki);
    c.write_low(0xA000, 0x42);
    CHECK(c.read_low(0x8000) == 0x00);
    CHECK(c.read_low(0xA000) == 0x42);
  }
  CHECK(guess_mapper(std::vector<std::uint8_t>(0x4000, 0)) == Mapper::Plain);
}

namespace {

const std::filesystem::path kMadMummy = kTapes / "madmummy.zip";

struct TapeLoad {
  int frames = -1;
  std::vector<std::uint8_t> cart_ram;
  std::string text;
};

// LOAD on BASIC Level III from a WAV, stopped at "* Loading end", with or without loader acceleration.
TapeLoad load_madmummy(bool accelerate, int limit) {
  auto s = boot("SC-3000", {{"accelerate_loaders", accelerate ? "true" : "false"}});
  s->insert_media(0, read_zip(kCarts / "basic3.zip", "basic3.bin"), "basic3.bin");
  REQUIRE(frames_to_ready(*s, 900) > 0);
  s->insert_media(1, read_zip(kMadMummy, "Pt1"), "madmummy1.wav");
  type(*s, "LOAD\n");
  press(*s, {"Play Tape"}, 3);
  TapeLoad out;
  for (int frame = 0; frame < limit; ++frame) {
    run(*s, 1);
    const auto text = screen_text(*s);
    if (text.find("Loading end") != std::string::npos) {
      out.frames = frame;
      out.text = text;
      break;
    }
  }
  if (out.frames < 0) {
    out.text = screen_text(*s);
  }
  auto* ram = domain(*s, "Cartridge RAM");
  REQUIRE(ram != nullptr);
  for (std::uint64_t a = 0; a < 0x8000; ++a) {
    out.cart_ram.push_back(ram->peek(a));
  }
  return out;
}

} // namespace

TEST_CASE("SC-3000: a WAV tape loads in real time and accelerated to the same memory (local)", "[sc3000][tape][local]") {
  if (!std::filesystem::exists(kMadMummy) || !std::filesystem::exists(kCarts / "basic3.zip")) {
    SKIP("needs the local BASIC cartridge and Mad Mummy tape");
  }
  const auto real = load_madmummy(false, 1600);
  const auto fast = load_madmummy(true, 1200);
  INFO("real " << real.frames << " accelerated " << fast.frames);
  REQUIRE(real.frames > 0);
  REQUIRE(fast.frames > 0);
  CHECK(fast.frames < real.frames);
  // BASIC's program memory starts after its workspace at &9800 (26,620 bytes free of 32K, &8000-&FFFF): the
  // loaded program is the same byte for byte. The few bytes below differ because the two runs stopped at
  // different moments (interrupt counters and stack residue).
  const std::size_t kProgram = 0x1800; // &9800 - &8000
  REQUIRE(real.cart_ram.size() == 0x8000);
  REQUIRE(fast.cart_ram.size() == 0x8000);
  const auto real_program = std::vector<std::uint8_t>(real.cart_ram.begin() + kProgram, real.cart_ram.end());
  const auto fast_program = std::vector<std::uint8_t>(fast.cart_ram.begin() + kProgram, fast.cart_ram.end());
  CHECK(real_program == fast_program);
  std::size_t nonzero = 0;
  for (const auto b : real_program) {
    nonzero += b != 0;
  }
  CHECK(nonzero > 100);
  CHECK(real.text.find("Found PRG") != std::string::npos);
}

namespace {

// A tool (hidden): boots BASIC (VITRINE_SC_CART, default the local basic3.bin), types VITRINE_SC_CMD (with '|' for
// RETURN), inserts VITRINE_SC_TAPE, optionally presses Play Tape (VITRINE_SC_PLAY=1) and runs VITRINE_SC_FRAMES
// frames, printing the screen to stderr; VITRINE_SC_TOP prints the most executed addresses.
TEST_CASE("SC-3000: debug (tool)", "[.sc3000dbg]") {
  const char* cmd = std::getenv("VITRINE_SC_CMD");
  const char* tape_path = std::getenv("VITRINE_SC_TAPE");
  const char* cart_path = std::getenv("VITRINE_SC_CART");
  const char* frames_env = std::getenv("VITRINE_SC_FRAMES");
  const char* model = std::getenv("VITRINE_SC_MODEL");
  const char* play = std::getenv("VITRINE_SC_PLAY");
  const char* top = std::getenv("VITRINE_SC_TOP");
  const char* sync = std::getenv("VITRINE_SC_SYNC");
  auto s = boot(model != nullptr ? model : "SC-3000", {{"accelerate_loaders", sync != nullptr && std::string(sync) == "accel" ? "true" : "false"}});
  if (cart_path != nullptr) {
    s->insert_media(0, read_file(cart_path), "cart.bin");
  } else if (std::filesystem::exists(kCarts / "basic3.zip")) {
    s->insert_media(0, read_zip(kCarts / "basic3.zip", "basic3.bin"), "basic3.bin");
  }
  REQUIRE(frames_to_ready(*s, 900) > 0);
  if (tape_path != nullptr) {
    s->insert_media(1, read_file(tape_path), std::filesystem::path(tape_path).filename().string());
  }
  if (cmd != nullptr) {
    std::string t = cmd;
    for (auto& c : t) {
      c = c == '|' ? '\n' : c;
    }
    type(*s, t);
  }
  if (play != nullptr) {
    press(*s, {"Play Tape"}, 3);
  }
  std::vector<std::uint64_t> counts;
  if (top != nullptr) {
    counts.assign(0x10000, 0);
    s->core().service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t pc) { ++counts[pc & 0xFFFF]; });
  }
  const int frames = frames_env != nullptr ? std::atoi(frames_env) : 60;
  for (int i = 0; i < frames; ++i) {
    run(*s, 1);
  }
  if (top != nullptr) {
    s->core().service<emu::ExecHooks>()->set_exec_hook({});
    std::vector<std::pair<std::uint64_t, std::uint32_t>> v;
    for (std::uint32_t a = 0; a < counts.size(); ++a) {
      if (counts[a] != 0) {
        v.push_back({counts[a], a});
      }
    }
    std::sort(v.rbegin(), v.rend());
    for (std::size_t i = 0; i < std::min<std::size_t>(40, v.size()); ++i) {
      std::fprintf(stderr, "%04X: %llu\n", v[i].second, static_cast<unsigned long long>(v[i].first));
    }
  }
  const auto text = screen_text(*s);
  for (std::size_t r = 0; r < 24; ++r) {
    std::fprintf(stderr, "|%s|\n", text.substr(r * 40, 40).c_str());
  }
  std::fprintf(stderr, "frame %llu lag %llu\n", static_cast<unsigned long long>(s->core().counters().frame),
               static_cast<unsigned long long>(s->core().counters().lag_count));
  if (const char* ram_path = std::getenv("VITRINE_SC_RAM")) {
    std::ofstream out(ram_path, std::ios::binary);
    auto* ram = domain(*s, "Cartridge RAM");
    if (ram != nullptr) {
      for (std::uint64_t a = 0; a < 0x8000; ++a) {
        out.put(static_cast<char>(ram->peek(a)));
      }
    }
  }
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  if (deck != nullptr) {
    std::fprintf(stderr, "tape blocks %zu pos %.1f len %.1f\n", deck->blocks().size(), deck->position_seconds(),
                 deck->length_seconds());
  }
}
} // namespace

TEST_CASE("SC-3000: the Othello Multivision starts its game and takes the keys on its case", "[sc3000][multivision]") {
  for (const char* model : {"FG-1000", "FG-2000"}) {
    DYNAMIC_SECTION(model) {
      cores::testing::TestMachine machine("sc3000", model);
      machine.run(400);
      CHECK(machine.lit_pixels() > 1000);
      const auto before = machine.picture();
      for (const char* key : {"Key 1", "P1 B1", "Key 4", "Key C"}) {
        machine.press({key}, 8, 60);
      }
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}
