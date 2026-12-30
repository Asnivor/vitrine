// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the behaviour (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/vdu_buffered.h, video/buffers.h and video/types.h

#include "cores/agon/vdp.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace vitrine::agon {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr float kRadians = static_cast<float>(kPi / 180.0);
constexpr std::uint8_t kLongOffsets = 0x10; // in the byte with the operation
constexpr std::uint8_t kFromBuffers = 0x20;
constexpr std::uint8_t kEachHasFormat = 0x40;

// The C library's sines aren't the same everywhere, and what is made of these ends in the picture and in the state.
struct Turn {
  double sine = 0;
  double cosine = 1;
};

Turn turn(double angle) {
  if (!(std::abs(angle) < 1e9)) {
    return {};
  }
  const double quarters = std::floor(angle / (kPi / 2) + 0.5);
  const double x = angle - quarters * (kPi / 2);
  const double xx = x * x;
  double sine = 0;
  double cosine = 0;
  for (int n = 16; n >= 2; n -= 2) {
    cosine = 1 - xx / ((n - 1) * n) * (n == 16 ? 1 : cosine);
    sine = 1 - xx / (n * (n + 1)) * (n == 16 ? 1 : sine);
  }
  sine *= x;
  switch (static_cast<std::int64_t>(quarters) & 3) {
  case 0:
    return {sine, cosine};
  case 1:
    return {cosine, -sine};
  case 2:
    return {-sine, -cosine};
  default:
    return {-cosine, sine};
  }
}

float tangent(double angle) {
  const Turn t = turn(angle);
  return t.cosine == 0 ? std::numeric_limits<float>::max() : static_cast<float>(t.sine / t.cosine);
}

int whole(float value, int lowest = -0x8000, int highest = 0x7FFF) {
  if (value != value) {
    return 0;
  }
  return value <= static_cast<float>(lowest)    ? lowest
         : value >= static_cast<float>(highest) ? highest
                                                : static_cast<int>(value);
}

float half_to_float(std::uint16_t raw) {
  const std::uint32_t sign = (raw & 0x8000U) << 16;
  std::uint32_t exponent = raw >> 10 & 0x1F;
  std::uint32_t fraction = raw & 0x3FF;
  if (exponent == 0) {
    const float value = static_cast<float>(fraction) / 16'777'216.0F;
    return sign != 0 ? -value : value;
  }
  exponent = exponent == 31 ? 255 : exponent + 127 - 15;
  fraction <<= 13;
  return std::bit_cast<float>(sign | exponent << 23 | fraction);
}

std::uint16_t float_to_half(float value) {
  const auto raw = std::bit_cast<std::uint32_t>(value);
  const auto sign = static_cast<std::uint16_t>(raw >> 16 & 0x8000);
  const int exponent = static_cast<int>(raw >> 23 & 0xFF) - 127 + 15;
  const std::uint32_t fraction = raw & 0x7FFFFF;
  if ((raw >> 23 & 0xFF) == 0xFF) {
    return static_cast<std::uint16_t>(sign | 0x7C00 | fraction >> 13);
  }
  if (exponent >= 31) {
    return static_cast<std::uint16_t>(sign | 0x7C00);
  }
  if (exponent <= 0) {
    return exponent < -10 ? sign : static_cast<std::uint16_t>(sign | (fraction | 0x800000) >> (14 - exponent));
  }
  return static_cast<std::uint16_t>(sign | static_cast<unsigned>(exponent) << 10 | fraction >> 13);
}

std::uint32_t word_at(std::span<const std::uint8_t> bytes, std::size_t count) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < count; ++i) {
    value |= std::uint32_t{bytes[i]} << (8 * i);
  }
  return value;
}

void put_word(std::span<std::uint8_t> bytes, std::uint32_t value, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i) {
    bytes[i] = static_cast<std::uint8_t>(value >> (8 * i));
  }
}

void multiply(std::span<const float> a, std::span<const float> b, std::span<float> result, std::size_t rows,
              std::size_t middle, std::size_t columns) {
  for (std::size_t row = 0; row < rows; ++row) {
    for (std::size_t column = 0; column < columns; ++column) {
      float sum = 0;
      for (std::size_t i = 0; i < middle; ++i) {
        sum += a[row * middle + i] * b[i * columns + column];
      }
      result[row * columns + column] = sum;
    }
  }
}

// By elimination; all zeros when there is none
std::vector<float> inverted(std::span<const float> matrix, std::size_t size) {
  std::vector<double> left(matrix.begin(), matrix.end());
  std::vector<double> right(size * size);
  for (std::size_t i = 0; i < size; ++i) {
    right[i * size + i] = 1;
  }
  for (std::size_t column = 0; column < size; ++column) {
    std::size_t best = column;
    for (std::size_t row = column + 1; row < size; ++row) {
      if (std::abs(left[row * size + column]) > std::abs(left[best * size + column])) {
        best = row;
      }
    }
    const double pivot = left[best * size + column];
    if (!(std::abs(pivot) > 1e-12)) {
      return std::vector<float>(size * size);
    }
    for (std::size_t i = 0; i < size; ++i) {
      std::swap(left[best * size + i], left[column * size + i]);
      std::swap(right[best * size + i], right[column * size + i]);
      left[column * size + i] /= pivot;
      right[column * size + i] /= pivot;
    }
    for (std::size_t row = 0; row < size; ++row) {
      const double factor = left[row * size + column];
      if (row == column || factor == 0) {
        continue;
      }
      for (std::size_t i = 0; i < size; ++i) {
        left[row * size + i] -= factor * left[column * size + i];
        right[row * size + i] -= factor * right[column * size + i];
      }
    }
  }
  std::vector<float> result(size * size);
  std::ranges::transform(right, result.begin(), [](double value) { return static_cast<float>(value); });
  return result;
}

Matrix matrix_in(const Block& block) {
  Matrix matrix{};
  for (std::size_t i = 0; i < matrix.size(); ++i) {
    matrix[i] = std::bit_cast<float>(word_at(std::span(block.bytes).subspan(i * 4), 4));
  }
  return matrix;
}

struct Place {
  float x;
  float y;
};

Place moved(const Matrix& m, float x, float y) { return {m[0] * x + m[1] * y + m[2], m[3] * x + m[4] * y + m[5]}; }

} // namespace

// Numbers

Vdp::NumberFormat Vdp::number_format(std::uint8_t code) {
  NumberFormat format{(code & 0x40) != 0, (code & 0x80) != 0, code & 0x1F};
  if (format.half && (code & 0x10) != 0) {
    format.shift -= 32;
  }
  return format;
}

float Vdp::to_float(std::uint32_t raw, NumberFormat format) {
  if (!format.fixed) {
    return format.half ? half_to_float(static_cast<std::uint16_t>(raw)) : std::bit_cast<float>(raw);
  }
  const float value = format.half ? static_cast<float>(static_cast<std::int16_t>(raw))
                                  : static_cast<float>(static_cast<std::int32_t>(raw));
  return static_cast<float>(std::ldexp(value, -format.shift));
}

std::uint32_t Vdp::from_float(float value, NumberFormat format) {
  if (!format.fixed) {
    return format.half ? float_to_half(value) : std::bit_cast<std::uint32_t>(value);
  }
  const double scaled = std::ldexp(static_cast<double>(value), format.shift);
  if (scaled != scaled) {
    return 0;
  }
  const double lowest = format.half ? -32768.0 : -2147483648.0;
  const auto number = static_cast<std::int64_t>(std::clamp(scaled, lowest, -lowest - 1));
  return static_cast<std::uint32_t>(number) & (format.half ? 0xFFFFU : 0xFFFFFFFFU);
}

// A byte with the format comes first, or one before each. An infinite number stands for one that couldn't be read.
bool Vdp::read_floats(std::span<float> values, bool from_buffer, bool advanced, bool each_has_format) {
  NumberFormat format;
  std::uint16_t source = 0;
  Offset offset;
  for (std::size_t i = 0; i < values.size(); ++i) {
    if (i == 0 || each_has_format) {
      const int code = read();
      if (code < 0) {
        return false;
      }
      format = number_format(static_cast<std::uint8_t>(code));
      if (from_buffer) {
        const int id = read16();
        offset = read_offset(advanced);
        if (id < 0 || offset.byte == kNowhere) {
          return false;
        }
        source = static_cast<std::uint16_t>(id);
      }
    }
    std::array<std::uint8_t, 4> raw{};
    if (from_buffer) {
      if (!copy_bytes(source, offset, raw.data(), format.bytes())) {
        return false;
      }
      offset.byte += static_cast<std::uint32_t>(format.bytes());
    } else if (!read_bytes(raw.data(), format.bytes())) {
      return false;
    }
    values[i] = to_float(word_at(raw, format.bytes()), format);
    if (values[i] == std::numeric_limits<float>::infinity()) {
      return false;
    }
  }
  return true;
}

// Matrices

Vdp::MatrixSize Vdp::matrix_size(std::uint16_t id) const {
  const auto found = matrices_.find(id);
  return found == matrices_.end() ? MatrixSize{} : found->second;
}

// One of another size fills what it can of the corner, unless it has to be the same.
bool Vdp::load_matrix(std::uint16_t id, std::span<float> matrix, MatrixSize size, bool part) {
  const MatrixSize stored = matrix_size(id);
  if (stored.count() == 0 || (!part && stored != size)) {
    return false;
  }
  for (std::size_t row = 0; row < std::min(stored.rows, size.rows); ++row) {
    Offset at{static_cast<std::uint32_t>(row * stored.columns * 4), 0};
    for (std::size_t column = 0; column < std::min(stored.columns, size.columns); ++column) {
      std::array<std::uint8_t, 4> raw{};
      if (!copy_bytes(id, at, raw.data(), raw.size())) {
        return false;
      }
      at.byte += 4;
      matrix[row * size.columns + column] = std::bit_cast<float>(word_at(raw, 4));
    }
  }
  return true;
}

void Vdp::store_matrix(std::uint16_t id, std::span<const float> matrix, MatrixSize size) {
  BlockPtr block = new_block(matrix.size() * 4);
  if (block == nullptr) {
    return;
  }
  for (std::size_t i = 0; i < matrix.size(); ++i) {
    put_word(std::span(block->bytes).subspan(i * 4), std::bit_cast<std::uint32_t>(matrix[i]), 4);
  }
  clear_buffer(id);
  buffers_[id].push_back(std::move(block));
  matrices_[id] = size;
}

// The inverse is worked out once, and becomes the buffer's second block.
bool Vdp::transform_of(std::uint16_t id, Matrix& matrix, Matrix& inverse) {
  constexpr std::size_t kBytes = 36;
  Buffer* const blocks = buffer(id);
  if (blocks == nullptr || blocks->empty() || blocks->front()->bytes.size() < kBytes) {
    return false;
  }
  matrix = matrix_in(*blocks->front());
  if (blocks->size() == 1) {
    BlockPtr block = new_block(kBytes);
    if (block == nullptr) {
      return false;
    }
    const std::vector<float> made = inverted(matrix, 3);
    for (std::size_t i = 0; i < made.size(); ++i) {
      put_word(std::span(block->bytes).subspan(i * 4), std::bit_cast<std::uint32_t>(made[i]), 4);
    }
    blocks->push_back(std::move(block));
  }
  if ((*blocks)[1]->bytes.size() < kBytes) {
    return false;
  }
  inverse = matrix_in(*(*blocks)[1]);
  return true;
}

void Vdp::affine_transform(std::uint16_t id, bool three_dimensions) {
  enum Operation : std::uint8_t {
    Identity,
    Invert,
    Rotate,
    RotateRadians,
    Multiply,
    Scale,
    Translate,
    TranslateProgram,
    Shear,
    Skew,
    SkewRadians,
    Transform,
    TranslateBitmap,
  };
  const int code = read();
  if (code < 0) {
    return;
  }
  const int what = code & 0x0F;
  const std::size_t axes = three_dimensions ? 3 : 2;
  const std::size_t columns = axes + 1;
  const MatrixSize size{static_cast<std::uint8_t>(columns), static_cast<std::uint8_t>(columns)};
  std::array<float, 16> storage{};
  const std::span<float> matrix = std::span(storage).first(size.count());
  for (std::size_t i = 0; i < columns; ++i) {
    matrix[i * columns + i] = 1;
  }
  const auto arguments = [&](std::span<float> values) {
    return read_floats(values, (code & kFromBuffers) != 0, (code & kLongOffsets) != 0, (code & kEachHasFormat) != 0);
  };
  std::array<float, 3> values{};
  const std::span<float> each_axis = std::span(values).first(axes);
  bool replace = false;
  switch (what) {
  case Identity:
    replace = true;
    break;
  case Invert:
    if (!load_matrix(id, matrix, size, false)) {
      return;
    }
    std::ranges::copy(inverted(matrix, columns), matrix.begin());
    replace = true;
    break;
  case Rotate:
  case RotateRadians: {
    const float unit = what == Rotate ? kRadians : 1.0F;
    if (!arguments(three_dimensions ? each_axis : each_axis.first(1))) {
      return;
    }
    const auto turned = [&](float angle) {
      const Turn t = turn(angle * unit);
      return std::pair(static_cast<float>(t.sine), static_cast<float>(t.cosine));
    };
    const auto [sin_x, cos_x] = turned(values[0]);
    if (!three_dimensions) {
      matrix[0] = cos_x;
      matrix[1] = sin_x;
      matrix[3] = -sin_x;
      matrix[4] = cos_x;
      break;
    }
    const auto [sin_y, cos_y] = turned(values[1]);
    const auto [sin_z, cos_z] = turned(values[2]);
    matrix[0] = cos_y * cos_z;
    matrix[1] = cos_y * sin_z;
    matrix[2] = -sin_y;
    matrix[4] = sin_x * sin_y * cos_z - cos_x * sin_z;
    matrix[5] = sin_x * sin_y * sin_z + cos_x * cos_z;
    matrix[6] = sin_x * cos_y;
    matrix[8] = cos_x * sin_y * cos_z + sin_x * sin_z;
    matrix[9] = cos_x * sin_y * sin_z - sin_x * cos_z;
    matrix[10] = cos_x * cos_y;
    break;
  }
  case Multiply:
    if (!arguments(each_axis.first(1)) || !load_matrix(id, matrix, size, false)) {
      return;
    }
    for (float& value : matrix.first(axes * columns)) {
      value *= values[0];
    }
    replace = true;
    break;
  case Scale:
    if (!arguments(each_axis)) {
      return;
    }
    for (std::size_t i = 0; i < axes; ++i) {
      matrix[i * columns + i] = values[i];
    }
    break;
  case Translate:
  case TranslateProgram:
    if (!arguments(each_axis)) {
      return;
    }
    if (what == TranslateProgram) {
      const Point scaled = scale(whole(values[0]), whole(values[1]));
      values[0] = static_cast<float>(scaled.x);
      values[1] = static_cast<float>(scaled.y);
    }
    for (std::size_t i = 0; i < axes; ++i) {
      matrix[i * columns + axes] = values[i];
    }
    break;
  case Shear:
  case Skew:
  case SkewRadians:
    if (!arguments(each_axis)) {
      return;
    }
    for (std::size_t i = 0; i < axes; ++i) {
      matrix[i * columns + (axes - 1 - i)] = what == Shear  ? values[i]
                                             : what == Skew ? tangent(values[i] * kRadians)
                                                            : tangent(values[i]);
    }
    break;
  case Transform:
    if (!arguments(matrix.first(axes * columns))) {
      return;
    }
    break;
  case TranslateBitmap: {
    const int number = read16();
    if (number < 0 || !arguments(each_axis.first(2))) {
      return;
    }
    const Bitmap* const shape = bitmap(static_cast<std::uint16_t>(number));
    if (shape == nullptr) {
      return;
    }
    matrix[axes] = values[0] * static_cast<float>(shape->width);
    matrix[axes + columns] = values[1] * static_cast<float>(shape->height);
    break;
  }
  default:
    return;
  }
  if (starved_) {
    return;
  }
  if (std::array<float, 16> existing{}; !replace && load_matrix(id, existing, size, false)) {
    std::array<float, 16> product{};
    multiply(matrix, existing, product, columns, columns, columns);
    storage = product;
  }
  store_matrix(id, matrix, size);
}

void Vdp::matrix_command(std::uint16_t id) {
  enum Operation : std::uint8_t {
    Set,
    SetValue,
    Fill,
    Diagonal,
    Add,
    Subtract,
    Multiply,
    ScalarMultiply,
    Submatrix,
    InsertRow,
    InsertColumn,
    DeleteRow,
    DeleteColumn,
  };
  const int code = read();
  const int rows = read();
  const int columns = read();
  if (columns < 0) {
    return;
  }
  const MatrixSize size{static_cast<std::uint8_t>(rows & 0x0F), static_cast<std::uint8_t>(columns & 0x0F)};
  std::vector<float> matrix(size.count());
  const auto arguments = [&](std::span<float> values) {
    return read_floats(values, (code & kFromBuffers) != 0, (code & kLongOffsets) != 0, false);
  };
  const auto at = [&](std::size_t row, std::size_t column) -> float& { return matrix[row * size.columns + column]; };
  // A whole one, as it was stored
  const auto whole_matrix = [&](int source, MatrixSize& stored) {
    stored = matrix_size(static_cast<std::uint16_t>(source));
    std::vector<float> values(stored.count());
    if (!values.empty() && !load_matrix(static_cast<std::uint16_t>(source), values, stored)) {
      values.clear();
    }
    return values;
  };
  const int what = code & 0x0F;
  switch (what) {
  case Set:
    if (!arguments(matrix)) {
      return;
    }
    break;
  case SetValue: {
    const int source = read16();
    const int row = read();
    const int column = read();
    if (column < 0 || row >= size.rows || column >= size.columns ||
        !load_matrix(static_cast<std::uint16_t>(source), matrix, size, false) ||
        !arguments({&at(static_cast<std::size_t>(row), static_cast<std::size_t>(column)), 1})) {
      return;
    }
    break;
  }
  case Fill: {
    float value = 0;
    if (!arguments({&value, 1})) {
      return;
    }
    std::ranges::fill(matrix, value);
    break;
  }
  case Diagonal: {
    std::vector<float> values(std::min(size.rows, size.columns));
    if (!arguments(values)) {
      return;
    }
    for (std::size_t i = 0; i < values.size(); ++i) {
      at(i, i) = values[i];
    }
    break;
  }
  case Add:
  case Subtract: {
    const int first = read16();
    const int second = read16();
    std::vector<float> other(matrix.size());
    if (second < 0 || !load_matrix(static_cast<std::uint16_t>(first), matrix, size) ||
        !load_matrix(static_cast<std::uint16_t>(second), other, size)) {
      return;
    }
    for (std::size_t i = 0; i < matrix.size(); ++i) {
      matrix[i] += what == Add ? other[i] : -other[i];
    }
    break;
  }
  case Multiply: {
    const int first = read16();
    const int second = read16();
    if (second < 0) {
      return;
    }
    const MatrixSize a = matrix_size(static_cast<std::uint16_t>(first));
    const MatrixSize b = matrix_size(static_cast<std::uint16_t>(second));
    if (a.count() == 0 || b.count() == 0) {
      return;
    }
    // In squares that hold them all
    const std::uint8_t side = std::max({size.rows, size.columns, a.rows, a.columns, b.rows, b.columns});
    const MatrixSize square{side, side};
    std::vector<float> left(square.count());
    std::vector<float> right(square.count());
    std::vector<float> product(square.count());
    if (!load_matrix(static_cast<std::uint16_t>(first), left, square) ||
        !load_matrix(static_cast<std::uint16_t>(second), right, square)) {
      return;
    }
    multiply(left, right, product, side, side, side);
    for (std::size_t row = 0; row < size.rows; ++row) {
      for (std::size_t column = 0; column < size.columns; ++column) {
        at(row, column) = product[row * side + column];
      }
    }
    break;
  }
  case ScalarMultiply: {
    const int source = read16();
    float factor = 0;
    if (source < 0 || !arguments({&factor, 1}) || !load_matrix(static_cast<std::uint16_t>(source), matrix, size)) {
      return;
    }
    for (float& value : matrix) {
      value *= factor;
    }
    break;
  }
  case Submatrix: {
    const int source = read16();
    const int first_row = read();
    const int first_column = read();
    if (first_column < 0) {
      return;
    }
    MatrixSize stored;
    const std::vector<float> values = whole_matrix(source, stored);
    if (values.empty()) {
      return;
    }
    const auto down = static_cast<std::size_t>(first_row);
    const auto across = static_cast<std::size_t>(first_column);
    for (std::size_t row = 0; row < size.rows && row + down < stored.rows; ++row) {
      for (std::size_t column = 0; column < size.columns && column + across < stored.columns; ++column) {
        at(row, column) = values[(row + down) * stored.columns + column + across];
      }
    }
    break;
  }
  case InsertRow:
  case InsertColumn:
  case DeleteRow:
  case DeleteColumn: {
    const int source = read16();
    const int index = read();
    if (index < 0) {
      return;
    }
    MatrixSize stored;
    const std::vector<float> values = whole_matrix(source, stored);
    if (values.empty()) {
      return;
    }
    const bool by_row = what == InsertRow || what == DeleteRow;
    const bool insert = what == InsertRow || what == InsertColumn;
    for (int row = 0; row < size.rows; ++row) {
      for (int column = 0; column < size.columns; ++column) {
        int from_row = row;
        int from_column = column;
        int& along = by_row ? from_row : from_column;
        if (insert && along == index) {
          continue;
        }
        if (along >= index) {
          along += insert ? -1 : 1;
        }
        if (from_row < stored.rows && from_column < stored.columns) {
          at(static_cast<std::size_t>(row), static_cast<std::size_t>(column)) =
              values[static_cast<std::size_t>(from_row * stored.columns + from_column)];
        }
      }
    }
    break;
  }
  default:
    break;
  }
  if (!starved_) {
    store_matrix(id, matrix, size);
  }
}

// What the matrices are for

void Vdp::transform_bitmap(std::uint16_t id) {
  constexpr int kResize = 1;
  constexpr int kExplicitSize = 2;
  constexpr int kTranslate = 4;
  const int options = read();
  const int transform = read16();
  const int source = read16();
  if (source < 0) {
    return;
  }
  const bool explicit_size = (options & kExplicitSize) != 0;
  int width = explicit_size ? static_cast<std::int16_t>(read16()) : 0;
  int height = explicit_size ? static_cast<std::int16_t>(read16()) : 0;
  Matrix matrix{};
  Matrix inverse{};
  const Bitmap* const found = bitmap(static_cast<std::uint16_t>(source));
  if (starved_ || found == nullptr || !transform_of(static_cast<std::uint16_t>(transform), matrix, inverse)) {
    return;
  }
  const Bitmap from = *found; // the result may take its place
  const auto from_width = static_cast<float>(from.width);
  const auto from_height = static_cast<float>(from.height);
  if (!explicit_size) {
    width = from.width;
    height = from.height;
  }
  int left = 0;
  int top = 0;
  if ((options & (kResize | kTranslate)) != 0) {
    Rect box{0x7FFF, 0x7FFF, -0x8000, -0x8000};
    for (const float x : {0.0F, from_width}) {
      for (const float y : {0.0F, from_height}) {
        const Place place = moved(matrix, x, y);
        box = {std::min(box.x1, whole(place.x)), std::min(box.y1, whole(place.y)), std::max(box.x2, whole(place.x)),
               std::max(box.y2, whole(place.y))};
      }
    }
    if ((options & kTranslate) != 0) {
      left = box.x1;
      top = box.y1;
    }
    if ((options & kResize) != 0 && !explicit_size) {
      width = box.x2 - left + 1;
      height = box.y2 - top + 1;
    }
  }
  if (width <= 0 || height <= 0) {
    return;
  }
  BlockPtr block = new_block(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
  if (block == nullptr) {
    return;
  }
  std::size_t to = 0;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x, ++to) {
      const Place place = moved(inverse, static_cast<float>(x + left), static_cast<float>(y + top));
      if (place.x >= 0 && place.x < from_width && place.y >= 0 && place.y < from_height) {
        block->bytes[to] = bitmap_pixel(from, static_cast<int>(place.x), static_cast<int>(place.y));
      }
    }
  }
  spend(static_cast<std::uint32_t>(block->bytes.size() * 4));
  clear_buffer(id);
  buffers_[id].push_back(std::move(block));
  make_bitmap(id, 1, width, height);
}

void Vdp::transform_data(std::uint16_t id) {
  constexpr int kHasSize = 0x01;
  constexpr int kHasOffset = 0x02;
  constexpr int kHasStride = 0x04;
  constexpr int kHasLimit = 0x08;
  constexpr int kEachBlock = 0x40;
  const int options = read();
  const int code = read();
  const int transform = read16();
  const int source = read16();
  if (source < 0) {
    return;
  }
  const bool advanced = (options & kLongOffsets) != 0;
  const bool from_buffers = (options & kFromBuffers) != 0;
  const auto argument = [&](int option, std::size_t bytes, std::uint32_t& value) {
    if ((options & option) == 0) {
      return true;
    }
    if (!from_buffers) {
      const int direct = bytes == 2 ? read16() : read();
      value = static_cast<std::uint32_t>(direct);
      return direct >= 0;
    }
    const int number = read16();
    Offset at = read_offset(advanced);
    std::array<std::uint8_t, 2> raw{};
    if (number < 0 || at.byte == kNowhere || !copy_bytes(static_cast<std::uint16_t>(number), at, raw.data(), bytes)) {
      return false;
    }
    value = word_at(raw, bytes);
    return true;
  };
  std::uint32_t count = 0;
  if (!argument(kHasSize, 1, count)) {
    return;
  }
  Offset start;
  if ((options & kHasOffset) != 0 && !from_buffers) {
    start = read_offset(advanced);
    if (start.byte == kNowhere) {
      return;
    }
  } else if ((options & kHasOffset) != 0) {
    const int number = read16();
    Offset at = read_offset(advanced);
    if (number < 0 || at.byte == kNowhere) {
      return;
    }
    std::array<std::uint8_t, 3> raw{};
    const std::size_t bytes = advanced ? 3 : 2;
    if (!copy_bytes(static_cast<std::uint16_t>(number), at, raw.data(), bytes)) {
      return;
    }
    start.byte = word_at(raw, bytes);
    if ((start.byte & 0x800000) != 0) {
      at.byte += 3;
      if (!copy_bytes(static_cast<std::uint16_t>(number), at, raw.data(), 2)) {
        return;
      }
      start = {start.byte & 0x7FFFFF, word_at(raw, 2)};
    }
  }
  std::uint32_t stride = 0;
  std::uint32_t limit = 0;
  if (!argument(kHasStride, 2, stride) || !argument(kHasLimit, 2, limit)) {
    return;
  }
  if (limit == 0) {
    limit = 0xFFFFFFFF;
  }
  const Buffer* const blocks = buffer(static_cast<std::uint16_t>(source));
  const MatrixSize size = matrix_size(static_cast<std::uint16_t>(transform));
  if (blocks == nullptr || size.count() == 0) {
    return;
  }
  if (count == 0) {
    count = size.rows - ((options & kHasSize) != 0 ? 0U : 1U);
  }
  std::vector<float> matrix(size.count());
  if (count == 0 || count > size.rows || !load_matrix(static_cast<std::uint16_t>(transform), matrix, size, false)) {
    return;
  }
  const NumberFormat format = number_format(static_cast<std::uint8_t>(code));
  const std::size_t each = format.bytes();
  if (stride == 0) {
    stride = static_cast<std::uint32_t>(each * count);
  }
  std::vector<float> values(std::max(size.rows, size.columns), 1.0F);
  std::vector<float> results(size.rows);
  Buffer made;
  Offset at = start;
  std::uint32_t left = limit;
  for (const BlockPtr& block : *blocks) {
    BlockPtr copy = new_block(block->bytes.size());
    if (copy == nullptr) {
      return;
    }
    copy->bytes = block->bytes;
    made.push_back(std::move(copy));
    if ((options & kEachBlock) != 0 && left != limit) {
      left = limit;
      at = {start.byte, static_cast<std::uint32_t>(made.size() - 1)};
    }
    for (; left != 0; --left) {
      const std::span<std::uint8_t> bytes = bytes_at(made, at, each * count);
      if (bytes.empty()) {
        break;
      }
      for (std::size_t i = 0; i < count; ++i) {
        values[i] = to_float(word_at(bytes.subspan(i * each), each), format);
      }
      multiply(matrix, values, results, size.rows, size.columns, 1);
      for (std::size_t i = 0; i < count; ++i) {
        put_word(bytes.subspan(i * each), from_float(results[i], format), each);
      }
      spend(static_cast<std::uint32_t>(size.count()));
      at.byte += stride;
    }
  }
  remove_users(id);
  buffers_[id] = std::move(made);
}

} // namespace vitrine::agon
