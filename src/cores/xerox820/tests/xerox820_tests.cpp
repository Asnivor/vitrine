// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Xerox 820, 820-II and Big Board: each monitor starts (local firmware), CP/M starts from 5.25-inch and 8-inch
// disks and answers a typed command, and a run is deterministic (local media).

#include "cores/cpm/tests/cpm_test_support.h"
#include "cores/xerox820/models.h"

#include <cctype>
#include <string>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "xerox820";

struct Start {
  const char* name;
  const char* model;
  const char* disk;
  const char* script;
};
const Start kStarts[] = {
    {"820, 5.25-inch", "820", "cpm2/unpacked/xerox820/cpm/130s22100ds_cpmrev3.imd", "~120A\n"},
    {"820, 8-inch", "820", "cpm2/dunfield/x820/X820-1.IMD", "~120A\n"},
    {"820-II, 5.25-inch", "820ii", "cpm2/unpacked/xerox820ii/cpm/820-ii_cpm22.imd", "~120L\n"},
    {"820-II, 8-inch", "820ii", "cpm2/dunfield/x820iicp/X820IICP.IMD", "~120L\n"},
    {"Big Board, 8-inch", "bigboard", "cpm2/dunfield/bigboard/BB1.IMD", "~60\n~60B\n"},
};

// The screen's memory, rows of 128 with 80 characters shown.
std::string screen(host::Session& session) {
  auto* video = domain(session, "Video RAM");
  std::string text;
  for (std::uint64_t row = 0; row < 24; ++row) {
    for (std::uint64_t column = 0; column < 80; ++column) {
      const auto code = video->peek(row * 128 + column) & 0x7F;
      text += code < 0x20 ? '.' : static_cast<char>(code);
    }
    text += '\n';
  }
  return text;
}

bool shows(host::Session& session, std::string_view text) { return screen(session).find(text) != std::string::npos; }

std::unique_ptr<host::Session> start_cpm(const Start& start) {
  auto session = boot(kCore, {{"model", start.model}});
  insert(*session, 0, kLocal / start.disk);
  return session;
}

} // namespace

TEST_CASE("Xerox 820: every monitor starts and takes a key (local)", "[xerox820][local]") {
  if (!have_firmware(kCore, true)) {
    SKIP("the Xerox 820's ROMs are not in tests/data/local/firmware");
  }
  const std::pair<const char*, const char*> greetings[] = {
      {"820", "BOOT SYSTEM"}, {"820ii", "Load System"}, {"bigboard", "system monitor"}};
  for (const auto& [model, greeting] : greetings) {
    INFO(model);
    const auto session = boot(kCore, {{"model", model}});
    run(*session, 120);
    type(*session, kCore, "\n", 60); // the Big Board's waits for this
    INFO(screen(*session));
    CHECK(shows(*session, greeting));
    CHECK(colours(*session) >= 2);
    const auto before = screen(*session);
    type(*session, kCore, "z", 20);
    INFO(screen(*session));
    CHECK(screen(*session) != before);
  }
}

TEST_CASE("Xerox 820: CP/M starts and answers a typed command (local)", "[xerox820][disk][local]") {
  if (!have_firmware(kCore, true)) {
    SKIP("the Xerox 820's ROMs are not in tests/data/local/firmware");
  }
  for (const auto& start : kStarts) {
    if (!std::filesystem::exists(kLocal / start.disk)) {
      SKIP("the Xerox 820's system disks are not in tests/data/local");
    }
    INFO(start.name);
    const auto session = start_cpm(start);
    type(*session, kCore, start.script);
    const bool started = run_until(*session, 60, [&] { return shows(*session, "A>") || shows(*session, "A0>"); });
    INFO(screen(*session));
    CHECK(started);
    if (started) {
      type(*session, kCore, "DIR\n", 400);
      INFO(screen(*session));
      CHECK(shows(*session, "COM"));
    }
  }
}

TEST_CASE("Xerox 820: a run is deterministic and a savestate halfway replays it (local)", "[xerox820][local]") {
  if (!have_firmware(kCore, true)) {
    SKIP("the Xerox 820's ROMs are not in tests/data/local/firmware");
  }
  for (const auto& start : kStarts) {
    if (!std::filesystem::exists(kLocal / start.disk)) {
      SKIP("the Xerox 820's system disks are not in tests/data/local");
    }
    INFO(start.name);
    check_deterministic([&] { return start_cpm(start); }, 400);
  }
}
