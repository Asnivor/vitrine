// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/hash.h"
#include "common/md5.h"
#include "common/sha1.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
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

TEST_CASE("SHA-1 matches the FIPS 180 test vectors", "[common][hash]") {
  CHECK(vitrine::sha1_hex(bytes_of("")) == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
  CHECK(vitrine::sha1_hex(bytes_of("abc")) == "a9993e364706816aba3e25717850c26c9cd0d89d");
  CHECK(vitrine::sha1_hex(bytes_of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) ==
        "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
  const std::string million(1'000'000, 'a');
  CHECK(vitrine::sha1_hex(bytes_of(million)) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
}

TEST_CASE("MD5 matches RFC 1321's test suite", "[common][hash]") {
  CHECK(vitrine::md5_hex(bytes_of("")) == "d41d8cd98f00b204e9800998ecf8427e");
  CHECK(vitrine::md5_hex(bytes_of("abc")) == "900150983cd24fb0d6963f7d28e17f72");
  CHECK(vitrine::md5_hex(bytes_of("message digest")) == "f96b697d7cb7938d525a2f31aaf161d0");
  CHECK(vitrine::md5_hex(bytes_of("12345678901234567890123456789012345678901234567890123456789012345678901234567890")) ==
        "57edf4a22be3c955ac49da2e2107b67a");
}
