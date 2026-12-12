// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The tape and disc survey (docs/electron.md §9.1): every UEF of TOSEC's Electron set loaded with CHAIN "" (*RUN when
// its first file is machine code), and every SSD/DSD booted with SHIFT+BREAK under the Plus 3 with the 1770 DFS, each
// run until its tape stops (or a time limit), then classified from what the machine shows. A tool, not a check
// (hidden: [.electron-survey]); it writes build/electron-survey.txt. The media is local only
// (tests/data/local/electron/tosec).

#include "electron_test_support.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace vitrine;
using namespace vitrine::electron_test;

namespace {

void press(host::Session& s, std::initializer_list<std::string> keys) {
  auto in = s.make_input();
  for (const auto& k : keys) {
    in.set_pressed(*s.controller().find_button(k), true);
  }
  for (int i = 0; i < 3; ++i)
    s.run_frame(in);
  for (int i = 0; i < 3; ++i)
    s.run_frame(s.make_input());
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    switch (c) {
    case ' ':
      press(s, {"Key SPACE"});
      break;
    case '"':
      press(s, {"Key SHIFT", "Key 2"});
      break;
    case '*':
      press(s, {"Key SHIFT", "Key Colon"});
      break;
    default:
      press(s, {std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c)))});
      break;
    }
  }
  press(s, {"Key RETURN"});
}

struct Result {
  std::string name, outcome, detail;
  int frames = 0;
};

unsigned threads() {
  if (const char* n = std::getenv("ELECTRON_SURVEY_THREADS"))
    return static_cast<unsigned>(std::max(1, std::atoi(n)));
  return std::max(2u, std::thread::hardware_concurrency());
}

std::string first_error(const std::string& text) {
  for (const char* e : {"Locked", "Bad program", "Data?", "Block?", "Header?", "File?", "Rewind tape", "Mistake",
                        "Not found", "Bad command", "Disc fault", "Bad", "Escape", "No room", "Syntax error"}) {
    if (text.find(e) != std::string::npos)
      return e;
  }
  return {};
}

std::string squash(std::string t) {
  std::replace(t.begin(), t.end(), '\n', '|');
  t.erase(std::unique(t.begin(), t.end(), [](char a, char b) { return a == ' ' && b == ' '; }), t.end());
  return t.size() > 160 ? t.substr(0, 160) : t;
}

// (no Catch2 assertions: these run on worker threads)
std::uint64_t reg_quiet(host::Session& s, const char* name) {
  for (const auto& r : s.core().service<emu::Debuggable>()->registers()) {
    if (r.name == name)
      return r.value;
  }
  return 0;
}

std::string screen_quiet(host::Session& s) {
  auto* mem = s.core().service<emu::MemoryDomains>();
  // (the ULA's RAM and the OS ROM's font, not the CPU's view: an Electron 64's shadow RAM hides the screen from it)
  auto* bus = mem->find("RAM");
  auto* os = mem->find("OS ROM");
  const int mode = static_cast<int>(reg_quiet(s, "MODE"));
  const auto base = static_cast<std::uint32_t>(reg_quiet(s, "SCREEN"));
  const bool text = mode == 3 || mode == 6;
  const bool wide = mode == 0 || mode == 3;
  if (!(mode == 0 || mode == 3 || mode == 4 || mode == 6)) {
    return "(mode " + std::to_string(mode) + ")";
  }
  const std::uint32_t mode_base = mode == 0 ? 0x3000 : mode == 3 ? 0x4000 : mode == 6 ? 0x6000 : 0x5800;
  const int columns = wide ? 80 : 40;
  const int rows = text ? 25 : 32;
  std::string out;
  for (int r = 0; r < rows; ++r) {
    for (int c = 0; c < columns; ++c) {
      std::uint32_t a = base + static_cast<std::uint32_t>((r * columns + c) * 8);
      while (a >= 0x8000)
        a -= 0x8000 - mode_base;
      std::uint8_t cell[8];
      bool blank = true;
      for (int i = 0; i < 8; ++i) {
        cell[i] = bus->peek(a + static_cast<std::uint32_t>(i));
        blank = blank && cell[i] == 0;
      }
      char ch = blank ? ' ' : '?';
      for (int g = 33; g < 127 && !blank; ++g) {
        bool match = true;
        for (int i = 0; i < 8 && match; ++i) {
          match = os->peek(static_cast<std::uint32_t>((g - 32) * 8 + i)) == cell[i];
        }
        if (match) {
          ch = static_cast<char>(g);
          break;
        }
      }
      out.push_back(ch);
    }
    out.push_back('\n');
  }
  return out;
}

std::uint64_t pc_of(host::Session& s) {
  for (const auto& r : s.core().service<emu::Debuggable>()->registers()) {
    if (r.name == "PC")
      return r.value;
  }
  return 0;
}

std::unique_ptr<host::Session> boot_quiet() {
  const auto* f = cores::find_core("electron");
  return std::make_unique<host::Session>(*f, sync_for(true, "None"), emu::SettingsValues(f->settings_schema()),
                                         options());
}

Result run_tape(const std::filesystem::path& file, bool star_run) {
  Result r;
  r.name = file.filename().string();
  auto s = boot_quiet();
  run(*s, 100);
  s->insert_media(0, read_file(file), r.name); // (slot 0: the tape)
  type(*s, star_run ? "*RUN" : "CHAIN \"\"");
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  int idle = 0;
  bool played = false;
  int f = 0;
  for (; f < 30000; ++f) {
    run(*s, 1);
    played = played || deck->playing() || deck->position_seconds() > 0.5; // (an accelerated header: within a frame)
    idle = deck->playing() ? 0 : idle + 1;
    if (played && idle > 1500)
      break; // (a multi-part loader's pause: up to 30 s)
    if (!played && f > 600)
      break;
  }
  run(*s, 300);
  r.frames = f;
  std::string text;
  try {
    text = screen_quiet(*s);
  } catch (...) {
    text = "(screen unreadable)";
  }
  const auto err = first_error(text);
  const auto pc = pc_of(*s);
  if (!err.empty()) {
    r.outcome = "error: " + err;
  } else if (deck->playing()) {
    r.outcome = "still loading";
  } else if (!played) {
    r.outcome = "never played";
  } else {
    r.outcome = pc < 0x8000 ? "running (PC in RAM)" : "running";
  }
  std::ostringstream d;
  d << "PC=" << std::hex << pc << " " << squash(text);
  r.detail = d.str();
  return r;
}

} // namespace

TEST_CASE("Electron survey: TOSEC's UEFs (local)", "[.electron-survey]") {
  const auto root = media_dir() / "tosec";
  if (!have_roms() || !std::filesystem::exists(root)) {
    SKIP("The Electron ROMs or TOSEC's set are not in tests/data/local");
  }
  std::vector<std::filesystem::path> files;
  for (const auto& e : std::filesystem::recursive_directory_iterator(root)) {
    auto ext = e.path().extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
    if (e.is_regular_file() && ext == ".uef")
      files.push_back(e.path());
  }
  std::sort(files.begin(), files.end());
  if (const char* only = std::getenv("ELECTRON_SURVEY_ONLY")) {
    std::erase_if(files, [&](const auto& p) { return p.filename().string().find(only) == std::string::npos; });
  }
  std::vector<Result> results(files.size());
  std::atomic<std::size_t> next{0};
  std::vector<std::thread> pool;
  for (unsigned t = 0; t < threads(); ++t) {
    pool.emplace_back([&] {
      for (std::size_t i; (i = next++) < files.size();) {
        Result r;
        try {
          r = run_tape(files[i], false);
          if (r.outcome == "error: Bad program" || r.outcome == "error: Locked") {
            r = run_tape(files[i], true);
            r.outcome += " (*RUN)";
          }
        } catch (const std::exception& e) {
          r.outcome = "rejected";
          r.detail = e.what();
        } catch (...) {
          r.outcome = "failed";
        }
        results[i] = r;
      }
    });
  }
  for (auto& t : pool)
    t.join();
  std::ofstream out(std::filesystem::path(VITRINE_SOURCE_DIR) / "build" / "electron-survey.txt");
  std::map<std::string, int> counts;
  for (std::size_t i = 0; i < files.size(); ++i) {
    const auto& r = results[i];
    ++counts[r.outcome];
    out << std::filesystem::relative(files[i], root).string() << "\t" << r.outcome << "\t" << r.frames << "\t"
        << r.detail << "\n";
  }
  for (const auto& [k, v] : counts) {
    out << "# " << k << ": " << v << "\n";
    UNSCOPED_INFO(k << ": " << v);
  }
  CHECK(true);
}

namespace {

Result run_disc(const std::filesystem::path& file) {
  Result r;
  r.name = file.filename().string();
  const auto* f = cores::find_core("electron");
  auto s = std::make_unique<host::Session>(*f, sync_for(true, "ADFSDFS"), emu::SettingsValues(f->settings_schema()),
                                           options());
  run(*s, 50);
  std::size_t drive = 0;
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == "drive_0")
      drive = i;
  }
  s->insert_media(drive, read_file(file), r.name);
  // SHIFT+BREAK: the DFS boots the disc
  auto in = s->make_input();
  in.set_pressed(*s->controller().find_button("Key SHIFT"), true);
  in.set_pressed(*s->controller().find_button("Key BREAK"), true);
  for (int i = 0; i < 5; ++i)
    s->run_frame(in);
  in.set_pressed(*s->controller().find_button("Key BREAK"), false);
  for (int i = 0; i < 40; ++i)
    s->run_frame(in);
  run(*s, 3000);
  r.frames = 3045;
  std::string text;
  try {
    text = screen_quiet(*s);
  } catch (...) {
    text = "(screen unreadable)";
  }
  std::string err;
  for (const char* e : {"Disc fault", "Disc error", "Not found", "File not found", "Bad command", "Bad", "Data?",
                        "Mistake", "No room", "Locked"}) {
    if (text.find(e) != std::string::npos) {
      err = e;
      break;
    }
  }
  const auto pc = pc_of(*s);
  r.outcome = !err.empty() ? "error: " + err : pc < 0x8000 ? "running (PC in RAM)" : "running";
  std::ostringstream d;
  d << "PC=" << std::hex << pc << " " << squash(text);
  r.detail = d.str();
  return r;
}

} // namespace

TEST_CASE("Electron survey: TOSEC's SSDs, booted (local)", "[.electron-disc-survey]") {
  const auto root = media_dir() / "tosec";
  if (!have_roms() || !std::filesystem::exists(root)) {
    SKIP("The Electron ROMs or TOSEC's set are not in tests/data/local");
  }
  std::vector<std::filesystem::path> files;
  for (const auto& e : std::filesystem::recursive_directory_iterator(root)) {
    auto ext = e.path().extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
    if (e.is_regular_file() && (ext == ".ssd" || ext == ".dsd"))
      files.push_back(e.path());
  }
  std::sort(files.begin(), files.end());
  std::vector<Result> results(files.size());
  std::atomic<std::size_t> next{0};
  std::vector<std::thread> pool;
  for (unsigned t = 0; t < threads(); ++t) {
    pool.emplace_back([&] {
      for (std::size_t i; (i = next++) < files.size();) {
        try {
          results[i] = run_disc(files[i]);
        } catch (const std::exception& e) {
          results[i].outcome = "rejected";
          results[i].detail = e.what();
        } catch (...) {
          results[i].outcome = "failed";
        }
      }
    });
  }
  for (auto& t : pool)
    t.join();
  std::ofstream out(std::filesystem::path(VITRINE_SOURCE_DIR) / "build" / "electron-disc-survey.txt");
  std::map<std::string, int> counts;
  for (std::size_t i = 0; i < files.size(); ++i) {
    ++counts[results[i].outcome];
    out << std::filesystem::relative(files[i], root).string() << "\t" << results[i].outcome << "\t" << results[i].detail
        << "\n";
  }
  for (const auto& [k, v] : counts)
    out << "# " << k << ": " << v << "\n";
  CHECK(true);
}
