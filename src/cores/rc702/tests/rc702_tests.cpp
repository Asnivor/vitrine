// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The RC702 and RC703, with local firmware and media: CP/M from each kind of disk to a prompt that takes every key, a
// printed line, a disk that keeps what was written on it, the maker's own tests, and a run that is deterministic.

#include "cores/cpm/tests/cpm_test_support.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "rc702";
const std::filesystem::path kDisks = kMedia / "mame-sl/rc702";

bool ready(const char* disk) { return have_firmware(kCore, true) && std::filesystem::exists(kDisks / disk); }

// What the machine prints while a script is typed.
std::string printed(host::Session& session, std::string_view script) {
  host::Typist typist(session.core(), kCore);
  typist.type(script);
  std::string text;
  for (int frame = 0; frame < 4000 && typist.busy(); ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
    const auto bytes = session.core().service<emu::Printer>()->printed();
    text.append(bytes.begin(), bytes.end());
  }
  return text;
}

// A machine at CP/M's prompt that prints all it shows from here on.
std::unique_ptr<host::Session> start(const char* model, const char* disk) {
  auto session = boot(kCore, {{"model", model}});
  insert(*session, 0, kDisks / disk);
  run(*session, 450);
  type(*session, kCore, "{Ctrl+P}", 10);
  return session;
}

} // namespace

TEST_CASE("RC702: a run is deterministic and a savestate halfway replays it (local)", "[rc702][local]") {
  if (!ready("cpm23.imd")) {
    SKIP("the Piccolo's ROMs or its disk are not in tests/data/local");
  }
  check_deterministic(
      [] {
        auto session = boot(kCore, {});
        insert(*session, 0, kDisks / "cpm23.imd");
        return session;
      },
      600);
}

TEST_CASE("RC702: CP/M starts on every model and prints (local)", "[rc702][disk][local]") {
  struct System {
    const char* model;
    const char* disk;
    const char* capacity; // of STAT's report
  };
  for (const auto& [model, disk, capacity] : {System{"rc702", "cpm23.imd", "2160: 128 Byte Record Capacity"},
                                              System{"rc702maxi", "cpm21-8inch.imd", "7200: 128 Byte Record Capacity"},
                                              System{"rc703", "cpm-rc703.imd", "6240: 128 Byte Record Capacity"}}) {
    if (!ready(disk)) {
      SKIP("the Piccolo's ROMs or its disks are not in tests/data/local");
    }
    const auto session = start(model, disk);
    const auto text = printed(*session, "STAT DSK:\n~400");
    INFO(model << "\n" << text);
    CHECK(text.find(capacity) != std::string::npos);
  }
}

TEST_CASE("RC702: every key makes its character (local)", "[rc702][local]") {
  if (!ready("cpm23.imd")) {
    SKIP("the Piccolo's ROMs or its disk are not in tests/data/local");
  }
  const auto session = start("rc702", "cpm23.imd");
  for (const std::string line :
       {"abcdefghijklmnopqrstuvwxyz", "0123456789", "-;:,./@|^", "[\\]", "!\"#$%&'()_=+*<>?`"}) {
    const auto shown = printed(*session, line + "~20\n~200");
    INFO(shown);
    CHECK(shown.find(line) != std::string::npos);
  }
}

TEST_CASE("RC702: a file on a disk of ours can be renamed and is still there (local)", "[rc702][disk][local]") {
  struct System {
    const char* model;
    const char* disk;
  };
  for (const auto& [model, disk] :
       {System{"rc702", "cpm23.imd"}, System{"rc702maxi", "cpm21-8inch.imd"}, System{"rc703", "cpm-rc703.imd"}}) {
    if (!ready(disk)) {
      SKIP("the Piccolo's ROMs or its disks are not in tests/data/local");
    }
    const auto session = start(model, disk);
    session->insert_media(1, std::vector<std::uint8_t>{0xC9}, "HELLO.COM");
    const auto text = printed(*session, "REN B:KEPT.COM=B:HELLO.COM\n~400DIR B:\n~300");
    INFO(model << "\n" << text);
    CHECK(text.find("KEPT     COM") != std::string::npos);
    const auto written = session->core().service<emu::MediaBay>()->written(1, 0);
    REQUIRE(written.has_value());
    REQUIRE_FALSE(written->image.empty());

    const auto again = start(model, disk);
    again->insert_media(1, written->image, "saved." + written->extension);
    const auto listed = printed(*again, "DIR B:\n~300");
    INFO(listed);
    CHECK(listed.find("KEPT     COM") != std::string::npos);
  }
}

TEST_CASE("RC702: the maker's test program passes the parts that need no plugs (local)", "[rc702][local]") {
  if (!ready("test.bin")) {
    SKIP("the Piccolo's ROMs or its test disk are not in tests/data/local");
  }
  const auto session = boot(kCore, {{"printer", "none"}});
  insert(*session, 0, kDisks / "test.bin");
  run(*session, 2000);
  auto* memory = domain(*session, "RAM");
  std::string text;
  for (std::uint64_t at = 0xF000; at < 0xF7D0; ++at) {
    const auto character = memory->peek(at);
    text += character >= ' ' && character < 0x7F ? static_cast<char>(character) : ' ';
  }
  INFO(text);
  for (const char* line : {"MEM refresh test :  OK", "DMA-test ch 0 - 1 :  OK", "CTC-test :  OK", "FDC_test :  OK"}) {
    CHECK(text.find(line) != std::string::npos);
  }
}
