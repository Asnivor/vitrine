// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/odyssey/odyssey.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <charconv>
#include <stdexcept>

namespace vitrine::cores::odyssey {

Card::Card(std::string_view links) {
  for (int i = 1; i <= 44; ++i) {
    nets_[i] = i;
  }
  int previous = 0;
  while (!links.empty()) {
    int pin = 0;
    const auto result = std::from_chars(links.data(), links.data() + links.size(), pin);
    if (result.ec != std::errc{} || pin < 1 || pin > 44) {
      throw std::invalid_argument("Odyssey card needs pin numbers from 1 to 44");
    }
    if (previous != 0) {
      const int old = nets_[pin];
      std::replace(nets_.begin(), nets_.end(), old, nets_[previous]);
    }
    links.remove_prefix(result.ptr - links.data());
    if (links.empty()) {
      break;
    }
    if ((links.front() != '-' && links.front() != ';') || links.size() == 1) {
      throw std::invalid_argument("Use '-' within a link and ';' between links");
    }
    previous = links.front() == '-' ? pin : 0;
    links.remove_prefix(1);
  }
}

Card numbered_card(int number) {
  // Service manual sheets 6500-8 and 6500-11. The later sheet restores 21-23 on no. 4.
  static constexpr std::string_view kLinks[] = {"",
                                                "2-4;6-8-14-16-20-22;30-34;31-39;35-37",
                                                "2-4;6-8",
                                                "2-4;6-8-10-20-22;30-34;31-39;35-37;42-44",
                                                "2-4;6-8-18;21-23;33-37-39",
                                                "2-4;6-8-10-20-22;21-23-25;30-34;31-33-39;35-37",
                                                "2-4;3-5-9;26-28-38",
                                                "2-4;6-8-10-14-16-20-22;13-27;23-25;30-34;31-39;35-37;42-44",
                                                "2-4;6-8-12-14-20-22;9-11-13;15-17;31-39;34-36;35-37",
                                                "2-4;6-24;21-23",
                                                "2-4;6-8-10-20-22-24;23-25;30-34;31-39;35-37",
                                                "2-4;6-8-12-14-20-22;9-11-13;15-17;31-39;34-36;35-37;38-40",
                                                "2-4;3-5-7;6-8-18;21-23;26-28;33-37-39"};
  return Card(kLinks[number]);
}

namespace {

// ln(1 + deficit/headroom) in millionths, with the odd terms through z^5.
int recovery(int deficit, int headroom) {
  const std::int64_t ratio = 1000000LL * deficit / (2 * headroom + deficit);
  const auto square = ratio * ratio / 1000000;
  return static_cast<int>(2 * (ratio + ratio * square / 3000000 + ratio * square / 1000000 * square / 5000000));
}

int delay(int voltage, int early, int swing, int origin, int span, int headroom) {
  const auto elapsed = recovery(early - voltage, headroom);
  return origin * 256 + static_cast<int>(256LL * span * elapsed / recovery(swing, headroom));
}

// One backward Euler step. Ohms times microfarads gives microseconds.
void charge(int& voltage, int target, int resistance, int capacitance, int rate) {
  const auto divisor = 1000000LL + static_cast<std::int64_t>(rate) * resistance * capacitance;
  const auto difference = 1000000LL * (target - voltage);
  voltage += static_cast<int>((difference + (difference < 0 ? -divisor : divisor) / 2) / divisor);
}

int parallel(int first, int second) {
  return static_cast<int>(static_cast<std::int64_t>(first) * second / (first + second));
}

} // namespace

bool Spot::active(int line) const { return enabled && line * 256 >= y - height / 2 && line * 256 < y + height / 2; }

bool Spot::touches(const Spot& other, int line) const {
  return active(line) && other.active(line) && std::abs(x - other.x) * 2 < width + other.width;
}

int Spot::coverage(int sample) const {
  return std::max(0, std::min(x + width / 2, sample + 256) - std::max(x - width / 2, sample));
}

void Circuit::reset(bool player_two) {
  crowbar = false;
  second = player_two;
  right = !second;
}

std::array<Spot, 4> Circuit::scan(const Card& card, const Controls& controls, int line) {
  const auto& knob = controls.knobs;
  const int headroom = controls.revised ? 5500000 : 4900000;
  const int rate = controls.overkal ? 15600 : 15720;
  const auto width = [&](int fixed) { return (fixed + controls.width) * 214; };
  const int height = (10000 + controls.height * 1000) * 279 / 1000;
  const auto pulse = [&](int x, int y, bool enabled) {
    return Spot{delay(x, 3600000, 1800000, 90, 530, headroom),
                delay(y, 4000000, 2000000, controls.overkal ? 20 : 16, controls.overkal ? 288 : 243, headroom),
                width(27), height, enabled};
  };
  const auto horizontal_pot = [&](Knob index) { return 3600000 - 1800 * knob[index]; };
  const auto vertical_pot = [&](Knob index) { return 4000000 - 2000 * knob[index]; };

  // C12 and C2 load the second control box only when strapped across its wipers.
  const int x = horizontal_pot(Horizontal2);
  const int y = vertical_pot(Vertical2);
  const int lower_x = 6800 + 25 * (1000 - knob[Horizontal2]);
  const int lower_y = 15000 + 50 * (1000 - knob[Vertical2]);
  charge(roulette_x, x, parallel(lower_x, 46800 - lower_x), 100, rate);
  charge(roulette_y, y, parallel(lower_y, 83000 - lower_y), 47, rate);
  const auto visible = [&](int tap) { return !(crowbar && card.joins(23, tap)); };
  Spot first = pulse(horizontal_pot(Horizontal1), vertical_pot(Vertical1), card.feeds(8) && visible(19));
  Spot other =
      pulse(card.joins(26, 28) ? roulette_x : x, card.joins(3, 5) ? roulette_y : y, card.joins(2, 4) && visible(21));

  // The speed wiper is a rheostat. Pin 30 normally supplies the direction too.
  if (card.feeds(20)) {
    const int resistance = (controls.revised ? 1500 : 3200) + 9 * (1000 - knob[Speed]);
    int drive = 0;
    if (card.joins(34, 36)) {
      drive = right ? 400000 : 5400000;
    } else if (card.joins(34, 30)) {
      drive = second ? 5400000 : 400000;
    }
    const int target = static_cast<int>(33000LL * drive / (33000 + resistance));
    charge(horizontal, target, parallel(resistance, 33000), 220, rate);
    horizontal = std::clamp(horizontal, 1500000, 4500000);
    const int english = knob[second ? English2 : English1];
    const int series = controls.revised ? 10000 : 8200;
    const int source = parallel(10000 + 100 * english, 110000 - 100 * english);
    charge(vertical, 4800000 - 3800 * english, source + (card.joins(42, 44) ? parallel(series, 6800) : series), 47,
           rate);
  }
  Spot ball = pulse(horizontal, vertical, card.feeds(20) && visible(25));

  const int top = controls.revised ? 39000 : 47000;
  const int bottom = 15000 + 25 * knob[Centre];
  const int rail = headroom + 700000;
  const auto divider = [&](int upper, int lower) {
    return static_cast<int>(static_cast<std::int64_t>(rail) * lower / (upper + lower));
  };
  // R1 of the delay circuit loads the displacement from the auxiliary divider.
  const int bias = divider(card.feeds(12) ? parallel(top, 39000) : top, bottom) - divider(top, 27500);
  Spot wall = pulse(2800000 + (card.feeds(12) ? bias * 2 / 3 : bias), 3000000, card.feeds(14));
  // J7 has no height pot. With R21 connected the lower part of the line forms the volleyball net.
  wall.y = ((controls.overkal ? 164 : 137) + (card.feeds(10) ? 65 : 0)) * 256;
  if (controls.revised) {
    first.width = width(15);
    other.width = width(22);
    ball.width = width(12);
    ball.height = (4700 + 1000 * controls.height) * 279 / 1000;
    wall.width = width(15);
  }
  if (controls.overkal) {
    // The photograph of the Spanish machine shows a line about half a player wide.
    first.width = other.width = width(45);
    first.height = other.height = 26 * 256;
  }
  wall.height = card.feeds(10) ? 131 * 256 : 524 * 256;

  // D1..D9 of J11. A player sets a latch, so consecutive overlapping lines cannot toggle it back.
  if (card.feeds(18) && card.joins(33, 37) && card.joins(33, 39) && first.touches(other, line)) {
    crowbar = true;
  }
  if (card.feeds(22)) {
    if (card.joins(35, 37) && first.touches(ball, line)) {
      second = false;
      right = !card.joins(13, 11);
    }
    if (card.joins(31, 39) && other.touches(ball, line)) {
      second = true;
      right = false;
      crowbar |= card.joins(31, 33);
    }
    if (wall.touches(ball, line)) {
      crowbar |= card.joins(13, 27);
      if (card.joins(13, 11)) {
        right = true;
      }
    }
  }
  return {first, other, ball, wall};
}

void Circuit::sync(emu::StateArchive& archive) {
  archive.sync("horizontal", horizontal);
  archive.sync("vertical", vertical);
  archive.sync("roulette_x", roulette_x);
  archive.sync("roulette_y", roulette_y);
  archive.sync("right", right);
  archive.sync("second", second);
  archive.sync("crowbar", crowbar);
}

} // namespace vitrine::cores::odyssey
