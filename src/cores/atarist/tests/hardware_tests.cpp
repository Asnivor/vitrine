// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/atarist.h"
#include "devices/storage/floppy/formats/atarist/st.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace vitrine::cores {
namespace {
const auto kSource = std::filesystem::path(VITRINE_SOURCE_DIR);
const auto kReference = kSource.parent_path() / "tools/newcores/ref/atarist/hatari/tests";

std::string contents(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    SKIP("Local Hatari test file unavailable");
  }
  return {std::istreambuf_iterator<char>(stream), {}};
}

std::string normalise(std::string value) {
  std::erase(value, '\r');
  // The captured hardware reports add the machine description as a second
  // line. Compare the address intervals from the first dollar sign.
  if (value.starts_with("Bus Error") && value.find('$') != std::string::npos) {
    value.erase(0, value.find('$'));
  }
  return value;
}

// The program writes its report on the boot disc, so this also exercises
// host write-back. On our fresh FAT12 disc the report is contiguous.
std::string report(const std::vector<std::uint8_t>& disc) {
  constexpr int kRoot = 11 * 512;
  constexpr int kData = 18 * 512;
  constexpr int kEntry = 32;
  for (int pos = kRoot; pos < kData; pos += kEntry) {
    if (std::string_view(reinterpret_cast<const char*>(disc.data() + pos + 8), 3) != "TXT") {
      continue;
    }
    const int cluster = disc[pos + 26] + 256 * disc[pos + 27];
    const int size = disc[pos + 28] + 256 * disc[pos + 29];
    const int offset = kData + (cluster - 2) * 1024;
    REQUIRE(cluster >= 2);
    REQUIRE(offset + size <= static_cast<int>(disc.size()));
    return std::string(disc.begin() + offset, disc.begin() + offset + size);
  }
  return {};
}

template <typename Check>
void run_program(const char* model, const char* program, int frames, Check check) {
  const auto& factory = atarist_factory();
  static host::FirmwareManager manager(kSource / "tests/data/local/firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("atarist.tos104.bin") || !options.firmware("atarist.keyboard")) {
    SKIP("Local TOS and keyboard ROMs unavailable");
  }
  const auto bytes = contents(kReference / program);
  const std::vector<std::uint8_t> executable(bytes.begin(), bytes.end());
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", std::string(model));
  host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  session.insert_media(0, devices::st_program_disc(executable), "test.st");
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {});
  }
  check(session);
}

void check_hardware(const char* model, const char* program, const char* expected, int frames) {
  const auto reference = normalise(contents(kReference / expected));
  run_program(model, program, frames, [&](host::Session& session) {
    const auto written = session.written_media();
    REQUIRE(written.size() == 1);
    const auto result = normalise(report(written.front().image));
    CHECK(result == reference);
  });
}
} // namespace

TEST_CASE("ST fullscreen bars stay aligned across all four borders", "[.atarist-hardware][st-screen]") {
  run_program("1040stfm", "screen/flixfull.prg", 300, [](host::Session& session) {
    // Hatari tests/screen/flix_st.png repeats the same gradient every
    // 32 low-resolution pixels. Our colour output doubles each pixel.
    const auto video = session.core().video();
    constexpr int kPeriod = 64;
    const auto first = video.row(0);
    REQUIRE(std::ranges::find(first, 0xffffffffu) != first.end());
    REQUIRE(std::ranges::find(first, 0xff000000u) != first.end());
    CHECK(std::ranges::equal(first.first(first.size() - kPeriod), first.subspan(kPeriod)));
    for (int row = 1; row < 480; ++row) {
      CAPTURE(row);
      REQUIRE(std::ranges::equal(first, video.row(row)));
    }
  });
}

TEST_CASE("ST cycle measurements", "[.atarist-hardware][st-cycles]") {
  check_hardware("1040stfm", "cycles/cyccheck.prg", "cycles/test_out.txt", 700);
}

TEST_CASE("ST bus errors for byte reads", "[.atarist-hardware][st-bus-byte]") {
  check_hardware("1040stfm", "buserror/buserr_b.prg", "buserror/results/st_b.txt", 700);
}

TEST_CASE("ST bus errors for word reads", "[.atarist-hardware][st-bus-word]") {
  check_hardware("1040stfm", "buserror/buserr_w.prg", "buserror/results/st_w.txt", 500);
}

TEST_CASE("Mega ST blitter measurements", "[.atarist-hardware][st-blitter]") {
  check_hardware("megast", "blitter/blitemu.ttp", "blitter/test_out.txt", 950);
}
} // namespace vitrine::cores
