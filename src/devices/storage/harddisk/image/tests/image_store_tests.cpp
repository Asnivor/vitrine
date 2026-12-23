// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/harddisk/image/image_store.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

using vitrine::devices::ImageStore;

namespace {

std::vector<std::uint8_t> numbered(std::size_t size) {
  std::vector<std::uint8_t> bytes(size);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 256);
  }
  return bytes;
}

void check(ImageStore& store, const std::vector<std::uint8_t>& original) {
  auto expected = original;
  const std::vector<std::uint8_t> written(5000, 0xA5); // over two page boundaries
  store.write(4000, written);
  std::copy(written.begin(), written.end(), expected.begin() + 4000);

  std::vector<std::uint8_t> all(original.size());
  store.read(0, all);
  CHECK(all == expected);
  CHECK(store.has_writes());
  CHECK(store.writes() == 1);

  // What was written, put on the original, is the image as it is now, and nothing lies past its end.
  auto patched = original;
  store.each_written([&](std::uint64_t offset, std::span<const std::uint8_t> bytes) {
    REQUIRE(offset + bytes.size() <= patched.size());
    std::copy(bytes.begin(), bytes.end(), patched.begin() + static_cast<std::ptrdiff_t>(offset));
  });
  CHECK(patched == expected);

  std::vector<std::uint8_t> past(16, 0xFF);
  store.read(original.size() - 8, past);
  CHECK(std::vector(past.begin() + 8, past.end()) == std::vector<std::uint8_t>(8, 0));
}

} // namespace

TEST_CASE("Image store: writes lie over the original, in memory", "[harddisk]") {
  const auto original = numbered(10'000); // the last page is a part of one
  ImageStore store(original);
  check(store, original);
  CHECK_FALSE(store.from_file());
}

TEST_CASE("Image store: a file is read as it is needed and never written", "[harddisk]") {
  const auto original = numbered(10'000);
  const auto path = std::filesystem::temp_directory_path() / "vitrine-image-store-test.img";
  std::ofstream(path, std::ios::binary)
      .write(reinterpret_cast<const char*>(original.data()), static_cast<std::streamsize>(original.size()));
  {
    ImageStore store(path);
    CHECK(store.from_file());
    check(store, original);
  }
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> after((std::istreambuf_iterator<char>(file)), {});
  CHECK(std::equal(after.begin(), after.end(), original.begin(), original.end(),
                   [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; }));
  file.close();
  std::filesystem::remove(path);
  CHECK_THROWS(ImageStore(path));
}
