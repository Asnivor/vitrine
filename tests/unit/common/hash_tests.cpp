// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/checksums.h"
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

TEST_CASE("The four checksums of a file are the same in one piece and in parts", "[common][hash]") {
  const auto sums = vitrine::checksums(bytes_of("abc"));
  CHECK(sums.crc32 == "352441c2");
  CHECK(sums.md5 == "900150983cd24fb0d6963f7d28e17f72");
  CHECK(sums.sha1 == "a9993e364706816aba3e25717850c26c9cd0d89d");
  CHECK(sums.sha256 == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(sums.has("352441C2"));
  CHECK(sums.has("A9993E364706816ABA3E25717850C26C9CD0D89D"));
  CHECK_FALSE(sums.has(""));
  CHECK_FALSE(sums.has("352441C"));
  // lengths round the end of a block, where the closing bits may need one more
  for (const std::size_t length : {0, 55, 56, 63, 64, 65, 119, 120, 200}) {
    const std::string text(length, 'x');
    vitrine::ChecksumMaker parts;
    for (std::size_t at = 0; at < length; at += 7) {
      parts.add(bytes_of(std::string_view(text).substr(at, 7)));
    }
    const auto pieces = parts.finish();
    const auto whole = vitrine::checksums(bytes_of(text));
    CAPTURE(length);
    CHECK(pieces.crc32 == whole.crc32);
    CHECK(pieces.md5 == whole.md5);
    CHECK(pieces.sha1 == whole.sha1);
    CHECK(pieces.sha256 == whole.sha256);
  }
}
