// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/image_changes.h"
#include "host/media/media_files.h"
#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <numeric>

using namespace vitrine;
using Catch::Matchers::ContainsSubstring;

namespace {

std::vector<std::uint8_t> contents(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void write(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// An image of 40,000 bytes with a changes file of two parts beside it, both gone afterwards.
struct Fixture {
  std::filesystem::path image = test::temp_path("changes.hdf");
  std::filesystem::path file = host::image_changes_path(image);
  std::vector<std::uint8_t> original = std::vector<std::uint8_t>(40000);
  host::ImageChanges changes;

  Fixture() {
    std::iota(original.begin(), original.end(), std::uint8_t{0});
    write(image, original);
    changes.image_identity = *host::sampled_sha1(image);
    changes.image_size = original.size();
    changes.parts = {{4096, std::vector<std::uint8_t>(4096, 0xAA)}, {39000, std::vector<std::uint8_t>(1000, 0x55)}};
  }
  ~Fixture() {
    std::error_code ec;
    for (const char* suffix : {"", ".vtd", ".vtd.bak", ".vtd.new"}) {
      std::filesystem::remove(std::filesystem::path(image) += suffix, ec);
    }
  }
  [[nodiscard]] std::vector<std::uint8_t> changed() const {
    auto bytes = original;
    std::fill_n(bytes.begin() + 4096, 4096, std::uint8_t{0xAA});
    std::fill_n(bytes.begin() + 39000, 1000, std::uint8_t{0x55});
    return bytes;
  }
};

} // namespace

TEST_CASE("An image's changes file reads back as it was saved", "[host][imagechanges]") {
  Fixture f;
  CHECK(f.file.filename().string() == f.image.filename().string() + ".vtd");
  CHECK_FALSE(host::load_image_changes(f.file));
  host::save_image_changes(f.file, f.changes);
  const auto read = host::load_image_changes(f.file);
  REQUIRE(read);
  CHECK(read->image_identity == f.changes.image_identity);
  CHECK(read->image_size == 40000);
  CHECK_FALSE(read->going_in);
  REQUIRE(read->parts.size() == 2);
  CHECK(read->parts[1].offset == 39000);
  CHECK(read->parts[1].bytes == f.changes.parts[1].bytes);
}

TEST_CASE("A damaged changes file is refused", "[host][imagechanges]") {
  Fixture f;
  host::save_image_changes(f.file, f.changes);
  const auto good = contents(f.file);
  auto bad = good;
  bad[200] ^= 1;
  write(f.file, bad);
  CHECK_THROWS_WITH(host::load_image_changes(f.file), ContainsSubstring("damaged"));
  write(f.file, {good.begin(), good.end() - 1});
  CHECK_THROWS_WITH(host::load_image_changes(f.file), ContainsSubstring("damaged"));
  write(f.file, {});
  CHECK_THROWS_WITH(host::load_image_changes(f.file), ContainsSubstring("damaged"));
}

TEST_CASE("Changes go into their image, and only theirs", "[host][imagechanges]") {
  Fixture f;
  host::save_image_changes(f.file, f.changes);
  SECTION("written, the changes file gone") {
    host::write_changes_into_image(f.image);
    CHECK(contents(f.image) == f.changed());
    CHECK_FALSE(std::filesystem::exists(f.file));
  }
  SECTION("another image of the same size: left alone") {
    auto other = f.original;
    other[0] ^= 1;
    write(f.image, other);
    CHECK_THROWS_WITH(host::write_changes_into_image(f.image), ContainsSubstring("not the image"));
    CHECK(contents(f.image) == other);
    CHECK(std::filesystem::exists(f.file));
  }
  SECTION("stopped half way last time: finished") {
    f.changes.going_in = true;
    host::save_image_changes(f.file, f.changes);
    auto half = f.original;
    std::fill_n(half.begin() + 4096, 4096, std::uint8_t{0xAA});
    write(f.image, half);
    host::write_changes_into_image(f.image);
    CHECK(contents(f.image) == f.changed());
  }
}
