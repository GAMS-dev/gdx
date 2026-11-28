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

// Translation of vdd.pas: the parser for VEDA data definition (.vdd) files
// and the data structures it fills.

#pragma once

#include <array>
#include <cstdint>
#include <ostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "gdlib/strhash.hpp"
#include "one_based_array.hpp"

// Global constants
#include "generated/gclgms.h"

namespace gdx2veda {

// Cube data definitions

// Errors during loading
extern int NumErr;
// VEDA data base name
extern std::string VEDAFlavor;

// Max gams dimension
constexpr int MaxGamsDim{10};
// Max gams suffixes
constexpr int MaxSuff{5};

// .LM is new: write both level and marginal
inline const OneBasedArray<std::string, MaxSuff> NameSuff{"l", "m", "lo", "up", "lm"};

// Max cube dimensions
constexpr int MaxDimension{50};
// Number of dimensions
extern int NumDimension;
// Position of the attributes
extern int AtrPos;
inline const std::string AtrDimension{"Attribute"};

// Dimension store
// ---------------
// Strings are stored in a hash table (TXStrHashList from gdlib) for easy
// searching. For iterating over the dimension store there are some arrays
// with integer lists which point into the hash object.

// Max number of tuples
constexpr int MaxTuple{20};
// Max unique attributes
constexpr int MaxDataEntry{500};
// Max sets to extract text
constexpr int MaxText{200};
// Max subsets to extract text
constexpr int MaxSubset{200};

class SubsetList {
  int dimension{};
  std::vector<int> list;
  bool assigned{};

public:
  bool AddSubset(int i, int k);
  [[nodiscard]] int GetCount() const;
  [[nodiscard]] int GetSubset(int i) const;
};

class DimensionStore {
  // String pool, case insensitive. The object of each string packs its
  // dimension number (high 16 bits) and tuple member number (low 16 bits).
  gdlib::strhash::TXStrHashList<int> StringStore;
  // Numbers of long dimension names
  OneBasedArray<int, MaxDimension> NameDimension;
  // Numbers of tuple members
  OneBasedArray<std::vector<int>, MaxDimension> DummyDimension;
  // Tuple members in each data entry
  OneBasedArray<std::vector<int>, MaxDataEntry> EntryMap;
  OneBasedArray<std::vector<int>, MaxText> TextMap;
  OneBasedArray<SubsetList, MaxSubset> subsetList;

  // Add new name to the string store. Also store its associated
  // dimension number (1..MaxDimension) and the tuple member (1..MaxTuple)
  int AddName(const std::string &s, int dim, int tuple);

public:
  DimensionStore();

  // Returns true if name is used already
  // global comparison in hash object (case insensitive)
  bool NameIsUsed(const std::string &s);

  // Returns false if name is used already
  // else a new dimension name is added
  bool AddNewTab(const std::string &s, int dimension);

  // Returns false if name is used already
  // else a new tuple member name is added to the dimension
  bool AddNewTupleIndex(const std::string &s, int dimension);

  // 0 if not found
  int GetDimensionS(const std::string &s);

  // Id but for number
  [[nodiscard]] int GetDimensionI(int h) const;

  // i=1..NumDimension
  [[nodiscard]] std::string GetTabName(int i) const;

  // Size of tuple in dimension i
  // 1 : normal one dimensional thing
  [[nodiscard]] int GetNumTuple(int i) const;

  // i=1..NumDimension
  // j=1..GetNumTuple(i)
  [[nodiscard]] std::string GetTuple(int i, int j) const;

  // i=1..NumDimension
  // j=1..GetNumTuple(i)
  [[nodiscard]] int GetTupleI(int i, int j) const;

  // Get hash for string s
  int GetHash(const std::string &s);

  // i = hash
  [[nodiscard]] std::string GetName(int i) const;

  // Get k-th hash for entry e
  [[nodiscard]] int EntryList(int e, int k) const;

  // Add k-th hash for entry e
  // true : success
  bool AddEntryList(int e, int k, int j);

  // Add k-th hash for text t
  // true: success
  bool AddTextList(int t, int k, int j);

  // Returns the number of tuple members for DimensionText list
  [[nodiscard]] int TextListLength(int t) const;

  // Return a tuple member of a DimensionText list
  [[nodiscard]] std::string TextList(int t, int k) const;

  // Return number of tuple members for dimension i
  [[nodiscard]] int DimensionListLength(int i) const;

  // Return j-th tuple member for dimension i
  [[nodiscard]] std::string DimensionList(int i, int j) const;

  // Return tuple member index for string stored in position h
  [[nodiscard]] int GetTupleIndex(int h) const;

  // Add tuple member to a subset in dimension i
  bool AddSubset(int subset, int i, const std::string &s);

  // Get number of tuple members for subset
  [[nodiscard]] int GetSubsetTuples(int subset) const;

  [[nodiscard]] int GetSubset(int subset, int i) const;
};

extern int NumDataEntry;
extern OneBasedArray<std::string, MaxDataEntry> AtrName, GamsName;
// 1:.L, 2:.M, 3:.LO, 4:.UP, 5:.LM
extern OneBasedArray<int, MaxDataEntry> GamsSuff;
extern OneBasedArray<int, MaxDataEntry> GamsDim;
// List of attributes whose records have to be skipped if zero
extern gdlib::strhash::TXStrHashList<std::nullptr_t> SuppressZero;

extern int NumText;
extern OneBasedArray<std::string, MaxText> GamsText;
extern OneBasedArray<bool, MaxText> ExpandMap;

// WHAT IS THE DIFFERENCE BETWEEN NEXTSET AND NEXTSUBSET?
// ------------------------------------------------------
// The subsets are entered as:
//    [SubSets]
//    subsetid  gamsset  tabid
//
// For tuples we have:
//    [SubSets]
//    subsetid  gamsset  tuple_element1 tuple_element2
//
// We assume the tuple elements are for the same dimension (tab).
//
// The array DimSubset[1..NumDimension] points to the start of a linked list.
// The array NextSet[i] points to the next set in the linked list. There may
// be several subset lines with the same subsetid and the same dimension. This
// is taken care of by another list called NextSubset.
//
// To walk this list we do:
//    n = DimSubset[i];
//    while (n > 0) {
//       // Subset[n] is the subsetid
//       k = n;
//       while (k > 0) {
//          // this is a complete subset with
//          //    i: dimension
//          //    n: subsetid
//          //    k: subset definition number
//          k = NextSubset[k];
//       }
//       n = NextSet[n];
//    }
//
// For parent sets we use:
//    [ParentSubSets]
//    subsetname gams2dname parentname childname    (*)
//    or
//    subsetname gams2dname childname parentname    (**)
//
// So in addition we need to store for a subset:
//    ParentOfSubset[k] = NoParent       <-> normal case
//                        ParentIsIndex1 <-> case (*)
//                        ParentIsIndex2 <-> case (**)

// Number of subset definitions (0..MaxSubset)
extern int NumSubset;
// Start of chain
extern OneBasedArray<int, MaxDimension> DimSubset;
extern OneBasedArray<std::string, MaxSubset> Subset;
extern OneBasedArray<std::string, MaxSubset> GamsSubset;
extern OneBasedArray<int, MaxSubset> NextSubset;
// Next set in chain
extern OneBasedArray<int, MaxSubset> NextSet;

enum class SubsetType : std::uint8_t {
  NoParent,
  ParentIsIndex1,
  ParentIsIndex2,
};

extern OneBasedArray<SubsetType, MaxSubset> ParentOfSubset;

// -1 or 1..NumDimension
extern int Parent;
extern OneBasedArray<int, MaxDimension> Children;
extern int NumChildren;

// [ParentDimensionTextAll]
struct ParentChildSet {
  std::string GamsSetName;
  // Dimension numbers
  int Index1{}, Index2{};
  // Dimension number
  int Child{};
};

extern OneBasedArray<ParentChildSet, MaxDimension> ParentDimensionText;
extern int NumParentDimensionTextSets;

// Delphi reports more than MaxLiteral literals as an error but keeps them, so
// the literals are vectors: literal i (1..NumLiteral) is at index i - 1.
constexpr int MaxLiteral{100};
extern std::vector<std::string> LiteralPool;
extern std::vector<int> LiteralUel;
extern int NumLiteral;

// The Delphi gdx2veda is built with assertions, and some of them fail on
// faulty .vdd files. Assert stays active in all builds and throws; main
// reports it as an internal error with exit code 1.
class AssertionFailure : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

inline void Assert(const bool condition, const char *expression) {
  if (!condition) {
    throw AssertionFailure{expression};
  }
}

void VddHelp();
void LoadVdd(const std::string &fn);
void DumpVdd(std::ostream &f);
void ReportError(const std::string &msg);

// Pascal short strings hold at most 255 characters. The Delphi code silently
// truncates longer strings wherever it assigns them to a short string, so the
// translation truncates in the same places.
std::string ShortString(const std::string &s);

extern DimensionStore dimensionStore;

// Indexed by gdxSpecValue (sv_valund..sv_acronym)
extern std::array<std::string, GMS_SVIDX_MAX> SpecialValueMapping;
extern std::array<bool, GMS_SVIDX_MAX> SpecialValueIsString;
extern std::array<bool, GMS_SVIDX_MAX> SpecialValueIsZero;

enum class Format : std::uint8_t {
  FormatVeda,
  FormatCSV,
};

struct Options {
  std::string TupleSeparator{"."};
  bool ShowAllSeparators{}, RelaxDimensionAll{};
  int ValueDim{1};
  bool SetsAllowedFlag{};
  OneBasedArray<bool, MaxDimension> SetsAllowed;
  std::string ScenarioSet;
  Format format{Format::FormatVeda};
};

extern Options options;

} // namespace gdx2veda
