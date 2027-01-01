// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/checksums.h"
#include "common/sha1.h"
#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/firmware/known_sums.h"
#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <iterator>
#include <filesystem>
#include <fstream>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

struct TempDir {
  std::filesystem::path path;
  explicit TempDir(const char* name) : path(vitrine::test::temp_path(name)) {
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

std::vector<std::uint8_t> blob(std::size_t n, std::uint8_t seed) {
  std::vector<std::uint8_t> v(n);
  for (std::size_t i = 0; i < n; ++i) {
    v[i] = static_cast<std::uint8_t>(seed + i * 3);
  }
  return v;
}

void put(const std::filesystem::path& p, const std::vector<std::uint8_t>& data) {
  std::filesystem::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary);
  out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

std::string sha(const std::vector<std::uint8_t>& d) { return sha1_hex(std::as_bytes(std::span(d))); }

} // namespace

TEST_CASE("A disc's subchannel file is found anywhere in the firmware folders, by its name or serial", "[firmware]") {
  const TempDir user("sbi-user"), bundled("sbi-bundled");
  const std::array folders{user.path, bundled.path};
  const auto found = [&](std::string_view names) {
    const auto bytes = host::FirmwareManager::find_subcode(folders, names);
    return bytes ? static_cast<int>(bytes->front()) : -1;
  };
  CHECK(found("SCES-02835 20001012|Game (Europe)|SCES-02835") == -1);
  put(bundled.path / "psx/sbi/SCES_028.35.SBI", {1});
  put(user.path / "deep/er/SLES-02965 Another Game (Disc 1).sbi", {2});
  put(user.path / "SLES-029.txt", {9});
  CHECK(found("SCES-02835 20001012|Game (Europe)|SCES-02835") == 1);
  CHECK(found("SLES-02965 20000101|x|SLES-02965") == 2);
  CHECK(found("SLES-12965 20000101|x|SLES-12965") == -1);
  // one pressing's file is for that pressing alone, and comes first there
  put(user.path / "SCES-02835 20001012.sbi", {3});
  CHECK(found("SCES-02835 20001012|x|SCES-02835") == 3);
  CHECK(found("SCES-02835 20000908|x|SCES-02835") == 1);
  put(user.path / "SLES-03189 102 Dogs.sbi", {5});
  CHECK(found("SLES-03189 20001001|x|SLES-03189") == 5);
  // a file called as the disc is
  put(user.path / "game (europe).lsd", {4});
  CHECK(found("SCES-02835 20000908|Game (Europe)|SCES-02835") == 4);
  CHECK(found("|Game (Europe)|") == 4);
}

// A mistyped SHA-1 matches no file, so the firmware is silently "missing" (the Master's MOS 3.50 ViewSheet was
// declared one digit short).
TEST_CASE("Every core declares its firmware SHA-1s as 40 lower-case hex digits", "[firmware]") {
  for (const auto* factory : cores::all_cores()) {
    REQUIRE(factory != nullptr);  // (the registry's list once ended in a null after a merge)
    for (const auto& req : factory->firmware()) {
      for (const auto& dump : req.known_dumps) {
        INFO(factory->info().id << " " << req.id << " " << dump.label << ": " << dump.sha1);
        CHECK(dump.sha1.size() == 40);
        CHECK(dump.sha1.find_first_not_of("0123456789abcdef") == std::string::npos);
      }
    }
  }
}

TEST_CASE("Firmware resolves by SHA-1, best status first, user before bundled", "[firmware]") {
  TempDir user("vitrine_fw_user");
  TempDir bundled("vitrine_fw_bundled");
  const auto ideal = blob(1024, 1);
  const auto acceptable = blob(1024, 2);
  const auto stranger = blob(1024, 3);

  emu::FirmwareRequirement req;
  req.id = "test.rom";
  req.description = "Test ROM";
  req.known_dumps = {{sha(ideal), 1024, "v1", emu::KnownDump::Status::Ideal},
                     {sha(acceptable), 1024, "v0", emu::KnownDump::Status::Acceptable}};

  host::FirmwareManager fw(user.path, bundled.path);
  CHECK_FALSE(fw.resolve(req).found());

  put(bundled.path / "sys" / "a.rom", acceptable);
  put(user.path / "whatever.bin", stranger);  // right size, unknown hash: ignored
  auto r = fw.resolve(req);
  REQUIRE(r.found());
  CHECK(r.source == host::FirmwareResolution::Source::Bundled);
  CHECK(r.dump->label == "v0");

  put(bundled.path / "sys" / "b.rom", ideal);
  r = fw.resolve(req);
  CHECK(r.dump->label == "v1");  // a better dump wins
  CHECK(r.source == host::FirmwareResolution::Source::Bundled);

  put(user.path / "mine.rom", ideal);
  r = fw.resolve(req);
  CHECK(r.source == host::FirmwareResolution::Source::User);  // same status: the user's wins

  // Many at once give the same, with a count of the files read.
  emu::FirmwareRequirement other = req;
  other.id = "test.other";
  other.known_dumps = {{sha(blob(512, 9)), 512, "none", emu::KnownDump::Status::Ideal}};
  const std::vector<emu::FirmwareRequirement> both{other, req};
  host::FirmwareManager::Progress progress;
  const auto many = fw.resolve_all(both, &progress);
  REQUIRE(many.size() == 2);
  CHECK_FALSE(many[0].found());
  CHECK(many[1].source == r.source);
  CHECK(many[1].path == r.path);
  CHECK(progress.total == 4);
  CHECK(progress.files == 4);

  // An explicit choice wins whatever it is.
  fw.set_override("test.rom", user.path / "whatever.bin");
  r = fw.resolve(req);
  CHECK(r.source == host::FirmwareResolution::Source::Override);
  CHECK_FALSE(r.dump.has_value());

  auto provider = fw.provider(std::span(&req, 1));
  CHECK(provider("test.rom") == stranger);
  CHECK_FALSE(provider("other").has_value());
}

// Those of the files that are here: the ones shipped, and on a developer's machine nearly all. A new one is missing
// until tools/firmware/checksums.py has run.
TEST_CASE("The checksums beside each firmware file's SHA-1 are its own", "[firmware]") {
  CHECK(host::known_sums("").crc32.empty());
  CHECK(host::known_sums("0000000000000000000000000000000000000000").sha256.empty());
  const std::filesystem::path source = VITRINE_SOURCE_DIR;
  host::FirmwareManager manager(source / "tests/data/local/firmware", source / "firmware");
  std::vector<emu::FirmwareRequirement> all;
  for (const auto* factory : cores::all_cores()) {
    const auto own = factory->firmware();
    all.insert(all.end(), own.begin(), own.end());
  }
  std::map<std::string, std::filesystem::path> files;
  for (const auto& found : manager.resolve_all(all)) {
    if (found.dump && found.dump->status != emu::KnownDump::Status::Bad) {
      files.emplace(found.sha1, found.path);
    }
  }
  CHECK(files.size() > 20);
  for (const auto& [sha1, path] : files) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(in), {}};
    const auto sums = checksums(std::as_bytes(std::span(bytes)));
    const auto known = host::known_sums(sha1);
    INFO(path.string());
    CHECK(known.crc32 == sums.crc32);
    CHECK(known.md5 == sums.md5);
    CHECK(known.sha256 == sums.sha256);
  }
}
