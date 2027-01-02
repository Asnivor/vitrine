// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/n64_rdp/blender.h"
#include "devices/video/n64_rdp/depth.h"
#include "devices/video/n64_rdp/processor.h"
#include "devices/video/n64_rdp/texture.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices::n64_rdp {

// Every command is carried out at once. drawing.h puts it on another thread.
class Software {
public:
  void bind(std::span<std::uint8_t> ram, std::span<std::uint8_t> hidden) {
    ram_ = ram;
    hidden_ = hidden;
  }
  std::span<std::uint8_t> tmem() { return textures_.bytes(); }
  std::uint64_t state(unsigned index) const { return state_[index]; }
  void finish() {}

  // Draws only every `of`th line of a picture, from `line` on, or none if that is 0. All else is done as always.
  void share_lines(unsigned line, unsigned of) {
    line_ = line;
    of_ = of;
  }

  void submit(const Command& command) {
    const auto opcode = command.opcode();
    const auto word = command.words[0];
    if ((opcode >= 8 && opcode < 16) || opcode == 0x36 || opcode == 0x24 || opcode == 0x25) {
      noise_ += 0x9e3779b9;
    }
    if (opcode >= 8 && opcode < 16) {
      draw(Primitive::triangle(command));
    } else if (opcode == 0x36 || opcode == 0x24 || opcode == 0x25) {
      if (((state_[0x2f] >> 52) & 3) == 3) {
        fill(word);
      } else if (opcode == 0x36) {
        draw(Primitive::rectangle(word));
      } else {
        draw(Primitive::textured_rectangle(command, ((state_[0x2f] >> 52) & 3) == 2));
      }
    } else if (opcode == 0x30 || (opcode >= 0x32 && opcode <= 0x35)) {
      textures_.command(word, state_[0x3d], ram_);
    } else if (opcode >= 0x2a) {
      state_[opcode] = word;
    }
  }

  template <class Archive>
  void sync_state(Archive& archive) {
    archive.sync_array("rdp_registers", std::span(state_));
    archive.sync("rdp_noise", noise_);
    textures_.sync_state(archive);
  }

private:
  bool draws_line(unsigned y) const { return of_ == 1 || (of_ != 0 && y % of_ == line_); }

  // A deterministic substitute for the RDP's source of noise: by the drawing and the place, whatever was drawn before.
  std::uint32_t noise_at(unsigned x, unsigned y) const {
    std::uint32_t value = noise_ ^ (y << 16 | x);
    value = (value ^ value >> 16) * 0x85ebca6b;
    value = (value ^ value >> 13) * 0xc2b2ae35;
    return value ^ value >> 16;
  }

  void write_byte(unsigned address, unsigned value) {
    address &= 0xffffff;
    if (address >= ram_.size()) {
      return;
    }
    ram_[address] = static_cast<std::uint8_t>(value);
    if (address & 1) {
      const auto bits = 3u << (address & 6);
      auto& hidden = hidden_[address >> 3];
      hidden = static_cast<std::uint8_t>((hidden & ~bits) | ((value & 1) ? bits : 0));
    }
  }

  unsigned read_half(unsigned address) const {
    address &= 0xfffffe;
    if (address >= ram_.size()) {
      return 0;
    }
    return (ram_[address] << 10) | (ram_[address + 1] << 2) | ((hidden_[address >> 3] >> (address & 6)) & 3);
  }

  void write_half(unsigned address, unsigned packed) {
    address &= 0xfffffe;
    if (address < ram_.size()) {
      ram_[address] = static_cast<std::uint8_t>(packed >> 10);
      ram_[address + 1] = static_cast<std::uint8_t>(packed >> 2);
      auto& hidden = hidden_[address >> 3];
      const unsigned shift = address & 6;
      hidden = static_cast<std::uint8_t>((hidden & ~(3u << shift)) | ((packed & 3) << shift));
    }
  }

  void draw(const Primitive& primitive) {
    const unsigned size = (state_[0x3f] >> 51) & 3;
    const unsigned cycle = (state_[0x2f] >> 52) & 3;
    if (!size || (cycle == 2 && size == 3)) {
      return;
    }
    // A function for each, as these two make the most difference to every dot.
    static constexpr auto kDraw = []<std::size_t... n>(std::index_sequence<n...>) {
      return std::array<void (Software::*)(const Primitive&), 12>{&Software::draw_dots<n / 3, n % 3 + 1>...};
    }(std::make_index_sequence<12>{});
    (this->*kDraw[cycle * 3 + size - 1])(primitive);
  }

  template <unsigned cycle, unsigned size>
  void draw_dots(const Primitive& primitive) {
    const auto image = state_[0x3f], scissor = state_[0x2d], modes = state_[0x2f];
    const unsigned width = ((image >> 32) & 1023) + 1;
    const auto tile = [&](unsigned offset) { return textures_.tile(primitive.tile + offset); };
    const std::array tiles{tile(0), tile(1), tile(2), tile(3), tile(4), tile(5), tile(6), tile(7)};
    const bool project = (modes & (1ULL << 51)) != 0;
    const bool gradients = cycle != 2 && (primitive.levels || (modes & (3ULL << 49)));
    const unsigned minimum = (state_[0x3a] >> 40) & 31;
    const unsigned start = image & 0xffffff;
    const unsigned depth = state_[0x3e] & 0xffffff;
    const bool fixed_depth = (modes & 4) != 0;
    const auto& zg = primitive.attributes[7];
    const auto slope = [](int d) { return static_cast<unsigned>((d < 0 ? ~d : d) >> 16); };
    const unsigned gradient = slope(zg.dx) + slope(zg.dy);
    const unsigned dz = fixed_depth ? state_[0x2e] & 65535 :
                        std::min(32768u, std::bit_floor(gradient | 1u) * 2);
    const int top = std::max(0, primitive.top >> 2);
    const int bottom = std::min(1024, (primitive.bottom + 3) >> 2);
    const Blender blender{unpack(state_[0x39]), unpack(state_[0x38]), static_cast<unsigned>(modes)};
    const unsigned dither_mode = (modes >> 36) & 15;
    const Combiner combiner(state_[0x3c], state_[0x3a], state_[0x3b], state_[0x2c]);
    const bool convert_first = (modes & (1ULL << 43)) == 0;
    const bool convert_second = (modes & (1ULL << 42)) == 0;
    const bool reuse_first = convert_second && (modes & (1ULL << 41));
    const bool second_texel = cycle == 1 && combiner.uses_second_texel();
    const bool aa = (modes & 8) != 0;
    const bool read = (modes & 64) != 0;
    const bool noisy = (dither_mode >> 2) == 2 || (dither_mode & 3) == 2 || (modes & 3) == 3;
    for (int y = top; y < bottom; ++y) {
      if (!draws_line(static_cast<unsigned>(y))) {
        continue;
      }
      if ((scissor & (1u << 25)) && (y & 1) != static_cast<int>((scissor >> 24) & 1)) {
        continue;
      }
      const auto span = primitive.span(y, scissor);
      for (int x = span.left; x < span.right; ++x) {
        const unsigned index = static_cast<unsigned>(y) * width + static_cast<unsigned>(x);
        const unsigned address = start + (index << (size - 1));
        if constexpr (cycle == 3) {
          const auto fill = static_cast<std::uint32_t>(state_[0x37]);
          if (size == 1) {
            write_byte(address, fill >> (24 - (address & 3) * 8));
            continue;
          }
          const auto half = [&](unsigned a) {
            const auto value = (fill >> ((a & 2) ? 0 : 16)) & 0xffff;
            write_half(a, (value << 2) | ((value & 1) ? 3 : 0));
          };
          half(address);
          if (size == 3) {
            half(address + 2);
          }
          continue;
        }
        if constexpr (cycle == 2) {
          // A copy gradient advances per doubleword, starting at the
          // clipped edge. Right-major triangles run their lanes backwards.
          const int distance = primitive.flip ? x - span.left : span.right - 1 - x;
          const unsigned lane = static_cast<unsigned>(distance) & (size == 1 ? 7 : 3);
          const int group = (distance >> (size == 1 ? 3 : 2)) * (primitive.flip ? 1 : -1);
          const auto coordinate = [&](unsigned n) {
            const auto delta = static_cast<std::int64_t>(primitive.attributes[n].dx & ~31) * group;
            return static_cast<int>(span.base[n] + delta) >> 16;
          };
          int s = coordinate(4), t = coordinate(5);
          if (project) {
            const int w = coordinate(6);
            s = perspective(s, w);
            t = perspective(t, w);
          }
          const auto word = textures_.copy_word(tiles[0], s, t, size == 1 ? lane >> 1 : lane,
                                                (modes & (1ULL << 47)) != 0);
          if (size == 1) {
            write_byte(address, word >> ((lane & 1) ? 0 : 8));
          } else if (!(modes & 1) || (word & 1)) {
            write_half(address, (word << 2) | ((word & 1) ? 3 : 0));
          }
          continue;
        }
        const auto mask = span.coverage(x);
        if (!mask || (!aa && !(mask & 1))) {
          continue;
        }
        unsigned coverage = mask == 255 ? 8 : std::popcount(mask);
        const int first = mask == 255 ? 0 : std::countr_zero(mask);
        const int sy = first >> 1, sx = (first & 1) * 2 + (sy & 1);
        const int dx = x - span.origin;
        const auto raw_z = zg.interpolate(span.base[7], dx, sx, sy, 10) >> 5;
        const unsigned z = fixed_depth ? (state_[0x2e] >> 13) & 0x3fff8 :
                           static_cast<unsigned>(std::clamp(raw_z, 0, 0x3ffff));
        const auto za = depth + index * 2;
        const auto original = read && size != 1 ? read_half(address) : 0;
        const auto extra = read && size == 3 ? read_half(address + 2) : 0;
        const auto previous = !read || size == 1 ? 7 : size == 2 ? original & 7 : (extra >> 7) & 7;
        if ((modes & 16) && !depth_test((modes >> 10) & 3, z, dz, read_half(za), previous, coverage)) {
          continue;
        }
        Colour shade{};
        if (primitive.shaded) {
          for (unsigned n = 0; n < 4; ++n) {
            shade[n] = clip_colour(primitive.attributes[n].interpolate(span.base[n], dx, sx, sy, 14) >> 4);
          }
        }
        Colour texel{}, next{};
        Lod lod;
        if (primitive.textured) {
          const auto coordinate = [&](unsigned n, int xstep, int ystep) {
            const auto& g = primitive.attributes[n];
            const auto delta = static_cast<std::int64_t>(g.dx & ~31) * (dx + xstep);
            return static_cast<int>(span.base[n] + delta + ystep * g.dy) >> 16;
          };
          const auto sample_at = [&](int xstep, int ystep) {
            const int s = coordinate(4, xstep, ystep), t = coordinate(5, xstep, ystep);
            if (!project) {
              return std::array{s, t};
            }
            const int w = coordinate(6, xstep, ystep);
            return std::array{perspective(s, w), perspective(t, w)};
          };
          const auto st = sample_at(0, 0);
          if (gradients) {
            const auto horizontal = sample_at(1, 0), vertical = sample_at(0, 1);
            const auto step = std::max({texture_step(horizontal[0] - st[0]), texture_step(horizontal[1] - st[1]),
                                        texture_step(vertical[0] - st[0]), texture_step(vertical[1] - st[1])});
            lod = texture_lod(static_cast<unsigned>(step), primitive.levels, minimum, modes);
          } else if (modes & (1ULL << 48)) {
            lod.second = 0;
          }
          texel = textures_.sample(tiles[lod.first & 7], st[0], st[1], modes, 0);
          if (convert_first) {
            texel = combiner.conversion.apply(texel);
          }
          if (second_texel) {
            next = reuse_first ? texel : textures_.sample(tiles[lod.second & 7], st[0], st[1], modes, 1, texel);
            if (convert_second) {
              next = combiner.conversion.apply(next);
            }
          }
        }
        auto pixel = combiner.combine(cycle == 1, shade, texel, next, lod.fraction);
        const auto noise = noisy ? noise_at(static_cast<unsigned>(x), static_cast<unsigned>(y)) : 0;
        const Dither dither(dither_mode, x, y, noise);
        pixel[3] = dither.modulate(pixel[3], coverage, blender.modes);
        const int threshold = modes & 2 ? static_cast<int>(noise >> 24) : blender.blend[3];
        if ((!coverage && aa) || ((modes & 1) && pixel[3] < threshold)) {
          continue;
        }
        Colour memory = size == 2 ? Colour{static_cast<int>((original >> 10) & 248),
                                            static_cast<int>((original >> 5) & 248),
                                            static_cast<int>(original & 248), 0}
                                  : unpack(((original >> 2) << 16) | (extra >> 2));
        const bool blending = (modes & 0x4000) || (aa && previous + coverage < 8);
        if (size == 1 && (address & 0xffffff) < ram_.size()) {
          memory.fill(ram_[address & 0xffffff]);
        }
        memory[3] = static_cast<int>(previous * 32);
        auto colour = blender.apply(pixel, memory, std::min(255, shade[3] + dither.alpha),
                                    cycle == 1, blending, previous + coverage >= 8);
        dither.round(colour);
        unsigned cvg = blending ? std::min(7u, previous + coverage) : (coverage - 1) & 7;
        switch ((modes >> 8) & 3) {
        case 1: cvg = (coverage + previous) & 7; break;
        case 2: cvg = 7; break;
        case 3: cvg = previous; break;
        }
        const auto r = static_cast<unsigned>(colour[0]);
        const auto g = static_cast<unsigned>(colour[1]);
        const auto b = static_cast<unsigned>(colour[2]);
        if (size == 1) {
          // An I8 framebuffer takes alternating red and green lanes.
          write_byte(address, (address & 1) ? g : r);
        } else if (size == 2) {
          write_half(address, ((r & 248) << 10) | ((g & 248) << 5) | (b & 248) | cvg);
        } else {
          write_half(address, (r << 10) | (g << 2) | ((g & 1) ? 3 : 0));
          write_half(address + 2, (b << 10) | (cvg << 7));
        }
        if (modes & 32) {
          write_half(za, pack_depth(z, dz));
        }
      }
    }
  }

  // In fill mode the 32-bit pattern follows the address, including
  // odd starts in 16-bit buffers. The scissor end is exclusive even
  // though the rectangle includes its bottom and right edges.
  void fill(std::uint64_t rect) {
    const auto image = state_[0x3f], scissor = state_[0x2d];
    const auto origin = static_cast<unsigned>(image & 0xffffff);
    const unsigned width = static_cast<unsigned>((image >> 32) & 1023) + 1;
    const unsigned size = static_cast<unsigned>((image >> 51) & 3);
    if (!size) {
      return;
    }
    const auto coord = [](std::uint64_t bits, unsigned shift) {
      return static_cast<unsigned>((bits >> (shift + 2)) & 1023);
    };
    const unsigned left = std::max(coord(rect, 12), coord(scissor, 44));
    const unsigned right = std::min(coord(rect, 44) + 1, coord(scissor, 12));
    const unsigned top = std::max(coord(rect, 0), coord(scissor, 32));
    const unsigned bottom = std::min(coord(rect, 32) + 1, coord(scissor, 0));
    const unsigned bytes = 1u << (size - 1);
    const auto colour = static_cast<std::uint32_t>(state_[0x37]);
    for (unsigned y = top; y < bottom; ++y) {
      if (!draws_line(y)) {
        continue;
      }
      if ((scissor & (1u << 25)) && (y & 1) != ((scissor >> 24) & 1)) {
        continue;
      }
      const auto row = origin + y * width * bytes;
      for (unsigned a = row + left * bytes; a < row + right * bytes; ++a) {
        write_byte(a, colour >> (24 - (a & 3) * 8));
      }
    }
  }

  std::span<std::uint8_t> ram_, hidden_;
  TextureMemory textures_;
  std::uint32_t noise_ = 1; // another number for every command that draws
  unsigned line_ = 0, of_ = 1;
  std::array<std::uint64_t, 64> state_{};
};

} // namespace vitrine::devices::n64_rdp
