/**
 * GAMS - General Algebraic Modeling System C++ API
 *
 * Copyright (c) 2017-2026 GAMS Software GmbH <support@gams.com>
 * Copyright (c) 2017-2026 GAMS Development Corp. <support@gams.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <initializer_list>

namespace gdx2veda {

// Fixed-size array indexed from 1 to Size, like the Pascal arrays
// `array[1..Size] of T` it replaces. Every access is bounds-checked, so an
// off-by-one error in the translation throws std::out_of_range instead of
// reading a neighbouring element.
//
// It wraps std::array instead of std::vector because std::vector<bool> is
// specialized and has no real bool references, while std::array<bool, N>
// stores plain bools.
template <typename T, std::size_t Size>
class OneBasedArray {
  std::array<T, Size> elements{};

public:
  OneBasedArray() = default;

  OneBasedArray(std::initializer_list<T> values) {
    assert(values.size() <= Size);
    std::copy(values.begin(), values.end(), elements.begin());
  }

  T &operator[](const int index) {
    return elements.at(static_cast<std::size_t>(index - 1));
  }

  const T &operator[](const int index) const {
    return elements.at(static_cast<std::size_t>(index - 1));
  }

  void fill(const T &value) {
    elements.fill(value);
  }

  [[nodiscard]] static constexpr int size() {
    return static_cast<int>(Size);
  }
};

} // namespace gdx2veda
