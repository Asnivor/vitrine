// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/hash.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string_view>

namespace {

std::span<const std::byte> bytes_of(std::string_view s) { return std::as_bytes(std::span(s.data(), s.size())); }

} // namespace

TEST_CASE("FNV-1a 64 matches the published test vectors", "[common][hash]") {
  CHECK(vitrine::fnv1a64({}) == 0xcbf29ce484222325ull);
  CHECK(vitrine::fnv1a64(bytes_of("a")) == 0xaf63dc4c8601ec8cull);
  CHECK(vitrine::fnv1a64(bytes_of("foobar")) == 0x85944171f73967e8ull);
}

TEST_CASE("FNV-1a 64 incremental updates equal a one-shot hash", "[common][hash]") {
  vitrine::Fnv1a64 h;
  h.update(bytes_of("foo"));
  h.update(bytes_of("bar"));
  CHECK(h.value() == vitrine::fnv1a64(bytes_of("foobar")));
}

TEST_CASE("to_hex is zero-padded lower-case", "[common][hash]") {
  CHECK(vitrine::to_hex(0) == "0000000000000000");
  CHECK(vitrine::to_hex(0xABCull) == "0000000000000abc");
  CHECK(vitrine::to_hex(0x85944171f73967e8ull) == "85944171f73967e8");
}
