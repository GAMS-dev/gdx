#ifndef GDX_VDD_H
#define GDX_VDD_H

#include <cstdint>
#include <fstream>
#include <map>
#include <string>

#include "../../gdlib/gmsdata.hpp"
#include "../../gdlib/strhash.hpp"
#include "../library/short_string.hpp"
#include "container.hpp"

namespace gdx2veda {

using Bool = uint8_t;

// Cube data definitions

// Errors during loading
extern int NumErr;
// Veda Data base name
extern library::ShortString VEDAFlavor;

// Max gams dimension
constexpr int MaxGamsDim{10};
// Max gams suffixes
constexpr int MaxSuff{5};

// .LM is new: write both level and marginal
const library::Container<std::string>
    NameSuff{{"l", "m", "lo", "up", "lm"}};

// Max cube dimensions
constexpr int MaxDimension{50};
// Number of dimensions
extern int NumDimension;

// Position of the runname
// extern int RunPos;
// Position of the attributes
extern int AtrPos;

// const std::string RunDimension { "Scenario" };
const std::string AtrDimension{"Attribute"};

// EK: The following arrays are now inside the DimensionStore class
// extern library::Container<std::string> NameDimension;
// extern library::Container<std::string> DummyDimension;

// Max number of tuples
constexpr int MaxTuple{20};
// Max unique attributes
constexpr int MaxDataEntry{500};
// Max sets to extract text
constexpr int MaxText{200};
// Max subsets to extract text
constexpr int MaxSubset{200};

extern int NumDataEntry;

extern library::Container<std::string> AtrName;
extern library::Container<library::ShortString> GamsName;
extern library::Container<int> GamsSuff;
extern library::Container<int> GamsDim;

// List of attributes whose records have to be skipped if zero
extern gdlib::strhash::TXStrHashList<std::nullptr_t> SuppressZero;

extern int NumText;

extern library::Container<library::ShortString> GamsText;
extern library::Container<int> DummyText;
extern library::Container<Bool> ExpandMap;

// Number of subset definitions (0..MaxSubset)
extern int NumSubset;

extern library::Container<int> DimSubset;
extern library::Container<library::ShortString> subset;
extern library::Container<std::string> GamsSubset;
extern library::Container<int> NextSubset;
// Next set in chain
extern library::Container<int> NextSet;

enum class Subset : uint8_t {
  NoParent,
  ParentIsIndex1,
  ParentIsIndex2
};

extern library::Container<Subset> ParentOfSubset;

// -1 or 1..NumDimension
extern int Parent;
extern library::Container<int> Children;
extern int NumChildren;

struct ParentChildSet {
  library::ShortString GamsSetName;
  // Dimension numbers
  int Index1{}, Index2{}, child{};
};

extern library::Container<ParentChildSet> ParentDimensionText;
extern int NumParentDimensionTextSets;

constexpr int MaxLiteral{100};

extern library::Container<library::ShortString> LiteralPool;
extern library::Container<int> LiteralUel;
extern int NumLiteral;

class SubsetList {
  int dimension{};
  gdlib::gmsdata::TXIntList list{};
  bool assigned{};

public:
  bool AddSubset(int i, int k);
  int GetCount();
  int GetSubset(int i);
};

class DimensionStore {
  gdlib::strhash::TXStrHashList<std::nullptr_t> StringStore{};
  library::Container<int> NameDimension{MaxDimension};
  library::Container<gdlib::gmsdata::TXIntList> DummyDimension{MaxDimension};
  library::Container<gdlib::gmsdata::TXIntList> EntryMap{MaxDataEntry};
  library::Container<gdlib::gmsdata::TXIntList> TextMap{MaxText};
  library::Container<SubsetList> subsetList{MaxSubset};

  // Add new name to the stringstore. Also store its associated
  // dimension number (1..MaxDimension) and the tuple member (1..MaxTuple)
  int AddName(const library::ShortString &s, int dim, int tuple);

public:
  // Returns true if name is used already
  // global comparison in hash object (case insensitive)
  bool NameIsUsed(const library::ShortString &s);

  // Returns false if name is used already
  // else a new dimension name is added
  bool AddNewTab(const library::ShortString &s, int dimension);

  // Returns false if name is used already
  // else a new tuple member name is added to the dimension
  bool AddNewTupleIndex(const library::ShortString &s, int dimension);

  // 0 if not found
  int GetDimensionS(const library::ShortString &s);

  // Id but for number
  int GetDimensionI(int h);

  // i=1..NumDimension
  library::ShortString GetTabName(int i);

  // Size of tuple in dimension i
  // 1 : normal one dimensional thing
  int GetNumTuple(int i);

  // i=1..NumDimension
  // j=1..getNumTuple(i)
  library::ShortString GetTuple(int i, int j);

  // i=1..NumDimension
  // j=1..getNumTuple(i)
  int GetTupleI(int i, int j);

  // Get hash for string s
  int GetHash(const library::ShortString &s);

  // i = hash
  library::ShortString GetName(int i);

  // Get k-th hash for entry e
  int EntryList(int e, int k);

  // Add k-th hash for entry e
  // true : success
  bool AddEntryList(int e, int k, int j);

  // Add k-th hash for text t
  // true: success
  bool AddTextList(int t, int k, int j);

  // Returns the number of tuple members for DimensionText list
  int TextListLength(int t);

  // Return a tuple member of a DimensionText list
  library::ShortString TextList(int t, int k);

  // Return number of tuple members for dimension i
  int DimensionListLength(int t);

  // Return j-th tuple member for dimension i
  library::ShortString DimensionList(int i, int j);

  // Return tuple member index for string stored in position h
  int GetTupleIndex(int h);

  // Add tuplemember to a subset in dimension i
  bool AddSubset(int subset, int i, const library::ShortString &s);

  // Get number of tuple members for subset
  int GetSubsetTuples(int subset);

  int GetSubset(int subset, int i);
};

extern DimensionStore dimensionStore;

extern std::map<gdxSpecValue, std::string> SpecialValueMapping;
extern std::map<gdxSpecValue, bool> SpecialValueIsString;
extern std::map<gdxSpecValue, bool> SpecialValueIsZero;

enum class Format : uint8_t {
  FormatVeda,
  FormatCSV
};

struct Options {
  std::string TupleSeparator;
  bool ShowAllSeparators{}, RelaxDimensionAll{};
  int ValueDim{};
  bool SetsAllowedFlag{};
  library::Container<Bool> SetsAllowed;
  std::string ScenarioSet;
  Format format;
};

extern Options options;

extern std::ofstream f;
extern int NumLine, NumToken, rc;
extern std::string Token, OrigLine, Line, ExpandedLine;
extern char CharTab;

void VddHelp();
void LoadVdd(const std::string &fn);
void DumpVdd(const std::ofstream &f);
void ReportError(const std::string &msg);

} // namespace gdx2veda

#endif // GDX_VDD_H
