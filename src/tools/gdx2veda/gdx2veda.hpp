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

// Translation of gdx2veda.dpr: writes the data of a GDX file as VEDA cube
// files (.vd, .vde and .vds) as defined by a .vdd file.

#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "one_based_array.hpp"
#include "vdd.hpp"

// Global constants
#include "generated/gclgms.h"

namespace gdx2veda {

// Delphi's TIndex: a tuple of UEL numbers
using Tuple = OneBasedArray<int, GMS_MAX_INDEX_DIM>;

// We need to maintain unique projections. This was done by a single large
// array with UELs. With tuples this is no longer possible, so we need to hash.
// The argument is not a string but a (small) array of UEL numbers.
//
// The Delphi version stores each tuple as a short string of its UEL numbers'
// bytes in a case-sensitive TXCSStrHashList. That class inherits the
// case-insensitive Compare of TXStrHashList, so the sorted order compares the
// bytes with ASCII letters upcased. The .vde and .vds records come out in this
// order, so this class keeps the same byte strings, comparison and quicksort.
class HashTuple {
  // Tuples in order of insertion, encoded as bytes
  std::vector<std::string> keys;
  // Explanatory text number (or mark) of each tuple
  std::vector<int> objects;
  std::unordered_map<std::string, int> indexOfKey;
  std::vector<int> sortMap;
  bool hasSortMap{}, sorted{};

  static std::string Encode(const Tuple &x, int n);
  static Tuple Decode(const std::string &s, int &n);
  static int Compare(const std::string &s1, const std::string &s2);
  [[nodiscard]] const std::string &SortedKey(int position) const;
  void QuickSort(int l, int r);
  void Sort();

public:
  void Add(const Tuple &x, int n, int mark);
  int Find(const Tuple &x, int n, int &mark) const;
  [[nodiscard]] int GetCount() const;
  [[nodiscard]] Tuple Get(int i, int &n) const;
  Tuple GetSorted(int i, int &n);
  // Store explanatory text number for tuple[i]
  void SetText(int i, int t);
  // Get explanatory text number for tuple[i]
  [[nodiscard]] int GetText(int i) const;
  // Get explanatory text number for sorted tuple[i]
  int GetSortedText(int i);
  // Reset object field to 0
  void ClearText();
};

class Projection {
  OneBasedArray<HashTuple, MaxDimension> tabs;

public:
  void AddUel(int dimension, const Tuple &x, int n, int mark);
  void AddInteger(int dimension, int k);
  [[nodiscard]] Tuple GetUel(int dimension, int i, int &n) const;
  Tuple GetSortedUel(int dimension, int i, int &n);
  [[nodiscard]] int GetInteger(int dimension, int i) const;
  [[nodiscard]] int GetCount(int dimension) const;
  int FindUel(int dimension, const Tuple &x, int n, int &mark) const;
  void SetText(int dimension, int i, int t);
  [[nodiscard]] int GetText(int dimension, int i) const;
  int GetSortedText(int dimension, int i);
  void ClearText(int dimension);
  void ClearAllText();
};

// Maps the index positions of a GAMS symbol to the tuple members of the
// dimensions (tabs) they belong to
class DataLineMapping {
  // v[dimension][tuple member - 1] is the index position, 0 if none.
  // Empty if the symbol has no index in this dimension.
  OneBasedArray<std::vector<int>, MaxDimension> v;

public:
  void Clear();
  void Insert(int dimension, int tupleIndex, int entryIndex);
  void WriteDataLines(const gdxUelIndex_t &indices);
};

int main(int argc, const char *argv[]);

} // namespace gdx2veda
