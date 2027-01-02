// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/ordered_worker.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <thread>

namespace {

// Notices an order that is missing, comes twice or comes too early.
struct Sums {
  std::uint64_t* sum;
  std::uint64_t* count;
  void operator()(std::uint32_t order) const {
    *sum = *sum * 1099511628211U + order;
    ++*count;
  }
};

} // namespace

TEST_CASE("An ordered worker carries out every order, once and in turn", "[ordered_worker]") {
  std::uint64_t sum = 0, count = 0, expected = 0, given = 0;
  {
    vitrine::OrderedWorker<std::uint32_t, Sums> worker(Sums{&sum, &count});
    const auto give = [&](std::uint32_t orders) {
      for (std::uint32_t index = 0; index < orders; ++index) {
        const auto order = static_cast<std::uint32_t>(given * 2654435761U);
        expected = expected * 1099511628211U + order;
        ++given;
        worker.push(order);
      }
    };
    worker.settle(); // nothing to do
    for (std::uint32_t round = 0; round < 3000; ++round) {
      give(round % 37);
      if (round % 5 == 0) {
        worker.publish();
      }
      if (round % 11 == 0) {
        worker.settle();
        REQUIRE(count == given);
        REQUIRE(sum == expected);
      }
      if (round % 500 == 0) { // long enough for it to fall asleep
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
    }
    give(300000); // more than it can hold
    worker.settle();
    CHECK(count == given);
    CHECK(sum == expected);
    give(7); // the end waits for these
  }
  CHECK(count == given);
  CHECK(sum == expected);
}

TEST_CASE("An ordered worker can be waited for as far as one order", "[ordered_worker]") {
  std::uint64_t sum = 0, count = 0;
  vitrine::OrderedWorker<std::uint32_t, Sums, 1> worker(Sums{&sum, &count});
  for (std::uint32_t order = 1; order <= 2000; ++order) {
    worker.push(order);
    if (order % 7 == 0) {
      worker.settle(order - 3);
      REQUIRE(worker.done() >= order - 3);
    }
  }
  worker.settle();
  CHECK(worker.done() == 2000);
  CHECK(count == 2000);
}
