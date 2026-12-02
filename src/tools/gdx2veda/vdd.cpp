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

#include "vdd.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "gdlib/utils.hpp"

namespace gdx2veda {

int NumErr{};
std::string VEDAFlavor{"MyVEDA"};

int NumDimension{};
int AtrPos{};

int NumDataEntry{};
OneBasedArray<std::string, MaxDataEntry> AtrName, GamsName;
OneBasedArray<int, MaxDataEntry> GamsSuff;
OneBasedArray<int, MaxDataEntry> GamsDim;
gdlib::strhash::TXStrHashList<std::nullptr_t> SuppressZero;

int NumText{};
OneBasedArray<std::string, MaxText> GamsText;
OneBasedArray<bool, MaxText> ExpandMap;

int NumSubset{};
OneBasedArray<int, MaxDimension> DimSubset;
OneBasedArray<std::string, MaxSubset> Subset;
OneBasedArray<std::string, MaxSubset> GamsSubset;
OneBasedArray<int, MaxSubset> NextSubset;
OneBasedArray<int, MaxSubset> NextSet;

OneBasedArray<SubsetType, MaxSubset> ParentOfSubset;

int Parent{-1};
OneBasedArray<int, MaxDimension> Children;
int NumChildren{};

OneBasedArray<ParentChildSet, MaxDimension> ParentDimensionText;
int NumParentDimensionTextSets{};

std::vector<std::string> LiteralPool;
std::vector<int> LiteralUel;
int NumLiteral{};

DimensionStore dimensionStore;

// Defaults
std::array<std::string, GMS_SVIDX_MAX> SpecialValueMapping{
    "8888888888", // sv_valund
    "9999999999", // sv_valna
    "+1e30",      // sv_valpin
    "-1e30",      // sv_valmin
    "0",          // sv_valeps
    "",           // sv_normal
    "",           // sv_acronym
};
std::array<bool, GMS_SVIDX_MAX> SpecialValueIsString{};
std::array<bool, GMS_SVIDX_MAX> SpecialValueIsZero{false, false, false, false, true, false, false};

Options options;

std::string ShortString(const std::string &s) {
  constexpr std::size_t maxLength{255};
  return s.length() > maxLength ? s.substr(0, maxLength) : s;
}

namespace {

std::ifstream vddFile;
// The .vdd file, or standard input for an empty file name like Pascal's
// Assign(f, '')
std::istream *vddInput{&vddFile};
int NumLine{}, NumToken{};
std::string Token, OrigLine, Line, ExpandedLine;
constexpr char CharTab{'\t'};

enum class Section : std::uint8_t {
  NoSection,
  DataBaseName,
  Dimensions,
  DataEntries,
  DimensionText,
  DimensionTextAll,
  SubSets,
  SpecialValues,
  ParentDimension,
  ParentDimensionTextAll,
  ParentSubSets,
  OptionSection,
};

// Delphi's String[63]
std::string String63(const std::string &s) {
  constexpr std::size_t maxLength{63};
  return s.length() > maxLength ? s.substr(0, maxLength) : s;
}

// Delphi's Trim removes all characters up to and including the blank
std::string Trim(const std::string &s) {
  const auto isBlankOrControl = [](const char c) {
    return static_cast<unsigned char>(c) <= ' ';
  };
  std::size_t first{};
  while (first < s.length() && isBlankOrControl(s.at(first))) {
    first++;
  }
  std::size_t last{s.length()};
  while (last > first && isBlankOrControl(s.at(last - 1))) {
    last--;
  }
  return s.substr(first, last - first);
}

// Delphi's Copy(s, index, MaxInt) with a 1-based index
std::string CopyFrom(const std::string &s, const std::size_t index) {
  return index > s.length() ? std::string{} : s.substr(index - 1);
}

// Delphi's Pos with a 1-based result, 0 if not found
std::size_t Pos(const char c, const std::string &s) {
  const std::size_t position{s.find(c)};
  return position == std::string::npos ? 0 : position + 1;
}

// Delphi's Write(' ':width) writes Abs(width) blanks, but at least one, since
// a negative width only left-aligns
std::string Blanks(const int width) {
  std::string blanks(static_cast<std::size_t>(std::max(std::abs(width), 1)), ' ');
  return blanks;
}

int Length(const std::string &s) {
  return static_cast<int>(s.length());
}

std::string Liner() {
  return " in line " + std::to_string(NumLine) + ": " + OrigLine;
}

bool GetLine() {
  NumToken = 0;
  while (std::getline(*vddInput, Line)) {
    NumLine++;
    // Like Delphi's ReadLn, accept CRLF line endings on every platform
    if (!Line.empty() && Line.back() == '\r') {
      Line.pop_back();
    }
    // Delphi reads into a short string
    Line = ShortString(Line);
    if (Line.empty() || Line.front() == '*') {
      continue;
    }
    OrigLine = Line;
    Line = Trim(Line);
    if (Line.empty()) {
      continue;
    }
    return true;
  }
  return false;
}

// Assumes the string is trimmed
bool GetToken1(std::string &line) {
  if (line.empty()) {
    Token.clear();
    return false;
  }

  NumToken++;
  if (line.front() == ',' || line.front() == ';' || line.front() == CharTab) {
    line = Trim(CopyFrom(line, 2));
    Token.clear();
    return true;
  }

  if (line.front() == '"') {
    line.front() = ' ';
    const std::size_t i{Pos('"', line)};
    if (i == 0) {
      line.front() = '"';
      ReportError("Unmatched \" for token " + std::to_string(NumToken) + Liner());
      Token = CopyFrom(line, 2);
      line.clear();
    } else {
      Token = line.substr(1, i - 2);
      line = Trim(CopyFrom(line, i + 1));
      // Get rid of blanks
      if (!line.empty() && (line.front() == ',' || line.front() == CharTab)) {
        line = Trim(CopyFrom(line, 2));
      }
    }
  } else {
    // Find separator
    std::size_t i{Pos(' ', line)};
    if (i == 0) {
      i = Pos(',', line);
      if (i == 0) {
        i = Pos(CharTab, line);
      }
    }

    // Last token
    if (i == 0) {
      Token = line;
      line.clear();
      return true;
    }
    Token = line.substr(0, i - 1);
    line = Trim(CopyFrom(line, i + 1));
  }
  return true;
}

bool GetToken() {
  return GetToken1(Line);
}

void AddExpandedToken(std::string s) {
  if (Pos(' ', s) != 0) {
    if (Pos('"', s) != 0) {
      s = '\'' + s + '\'';
    } else {
      s = '"' + s + '"';
    }
  }
  if (ExpandedLine.empty()) {
    ExpandedLine = s;
  } else {
    ExpandedLine += ' ' + s;
  }
}

// A tab name in the line expands to its tuple members. The Delphi version
// calls itself after the expansion; the loop does the same.
bool GetExpandedToken() {
  while (true) {
    // Pending expanded tokens?
    if (GetToken1(ExpandedLine)) {
      return true;
    }

    // Can we get an unexpanded token?
    if (!GetToken1(Line)) {
      return false;
    }

    // Is this a long tab name?
    const int h{dimensionStore.GetHash(Token)};
    if (h == -1) {
      // Not found
      return true;
    }
    if (dimensionStore.GetTupleIndex(h) > 0) {
      // Not a tab name
      return true;
    }

    // Expand and store in ExpandedLine, then try again
    const int i{dimensionStore.GetDimensionI(h)};
    for (int j{1}; j <= dimensionStore.GetNumTuple(i); j++) {
      AddExpandedToken(dimensionStore.GetTuple(i, j));
    }
  }
}

void ReadSpecialValueMapping(const gdxSpecValue sv) {
  GetToken();
  SpecialValueMapping.at(sv) = Token;
  // If a number we don't need to quote it when exporting to a csv file
  double v{};
  int code{};
  utils::val(Token, v, code);
  SpecialValueIsString.at(sv) = code != 0;
  // See if zero or blank
  SpecialValueIsZero.at(sv) = Trim(Token).empty() || (code == 0 && v == 0.0);
}

int FindSuff(const std::string &suff) {
  for (int i{1}; i <= MaxSuff; i++) {
    if (utils::sameText(suff, NameSuff[i])) {
      return i;
    }
  }
  return 0;
}

bool CheckParent() {
  NumChildren = 0;

  if (Token.empty()) {
    return false;
  }

  const int i{dimensionStore.GetDimensionS(Token)};
  if (i == 0) {
    ReportError("ParentDimension: Tab " + Token + " is not declared");
    return false;
  }

  if (dimensionStore.GetNumTuple(i) != 1) {
    ReportError("ParentDimension: Tab " + Token + " is not one-dimensional");
    return false;
  }

  GetToken();
  Parent = i;
  return true;
}

void CheckChildren() {
  while (!Token.empty()) {
    const int i{dimensionStore.GetDimensionS(Token)};
    if (i == 0) {
      ReportError("ParentDimension: Tab " + Token + " is not declared");
      return;
    }

    if (dimensionStore.GetNumTuple(i) != 1) {
      ReportError("ParentDimension: Tab " + Token + " is not one-dimensional");
      return;
    }

    for (int j{1}; j <= NumChildren; j++) {
      if (Children[j] == i) {
        ReportError("Duplicate child: " + Token);
        return;
      }
    }

    NumChildren++;
    Children[NumChildren] = i;

    GetToken();
  }
}

bool StoreDimensionTextSet(int &index) {
  // Token is parent or child tab
  const int i{dimensionStore.GetDimensionS(Token)};
  if (i == 0) {
    ReportError("ParentDimensionTextAll: Tab " + Token + " is not declared");
    return false;
  }

  index = i;
  GetToken();
  return true;
}

void SetsAllowed() {
  GetToken();
  while (!Token.empty()) {
    const int k{dimensionStore.GetDimensionS(Token)};
    if (k == 0) {
      ReportError("SetsAllowed: Tab " + Token + " is not found");
      return;
    }
    options.SetsAllowed[k] = true;
    GetToken();
  }
  options.SetsAllowedFlag = true;
}

bool IsLiteral(const std::string &s) {
  return !s.empty() && s.front() == '/' && s.back() == '/';
}

std::string CleanLiteral(std::string s) {
  s.erase(0, 1);
  if (!s.empty()) {
    s.pop_back();
  }
  return s;
}

} // namespace

bool SubsetList::AddSubset(const int i, const int k) {
  if (!assigned) {
    assigned = true;
    dimension = i;
  } else if (i != dimension) {
    return false;
  }
  list.push_back(k);
  return true;
}

int SubsetList::GetCount() const {
  return static_cast<int>(list.size());
}

int SubsetList::GetSubset(const int i) const {
  return list.at(static_cast<std::size_t>(i - 1));
}

DimensionStore::DimensionStore() {
  NameDimension.fill(-1);
}

bool DimensionStore::NameIsUsed(const std::string &s) {
  return StringStore.IndexOf(s.c_str()) != -1;
}

int DimensionStore::AddName(const std::string &s, const int dim, const int tuple) {
  // Pack dim, tuple into one 32 bit integer
  const int k{(dim * 0x10000) + tuple};

  // Store string + payload. Like in Delphi, a name that is already stored
  // keeps its payload, and its existing index is returned.
  const int result{StringStore.AddObject(s.c_str(), s.length(), k)};

  // Check (debugging)
  Assert(StringStore.IndexOf(s.c_str()) == result, "StringStore.IndexOf(s.c_str()) == result");
  return result;
}

bool DimensionStore::AddNewTab(const std::string &s, const int dimension) {
  Assert(NameDimension[dimension] == -1, "NameDimension[dimension] == -1");
  NameDimension[dimension] = AddName(s, dimension, 0);
  const bool result{NameDimension[dimension] != -1};

  if (result) {
    options.SetsAllowed[dimension] = false;
  }
  return result;
}

bool DimensionStore::AddNewTupleIndex(const std::string &s, const int dimension) {
  Assert(NameDimension[dimension] != -1, "NameDimension[dimension] != -1");
  const int k{GetNumTuple(dimension)};
  const int j{AddName(s, dimension, k + 1)};
  if (j == -1) {
    return false;
  }

  DummyDimension[dimension].push_back(j);
  return true;
}

int DimensionStore::GetTupleIndex(const int h) const {
  if (h == -1) {
    return 0;
  }

  // The least significant 16 bits as a signed integer (Delphi's SmallInt)
  return static_cast<std::int16_t>(static_cast<std::uint32_t>(*StringStore.GetObject(h)) & 0xFFFFU);
}

int DimensionStore::GetDimensionI(const int h) const {
  if (h == -1) {
    return 0;
  }

  return static_cast<int>(static_cast<std::uint32_t>(*StringStore.GetObject(h)) >> 16U);
}

int DimensionStore::GetDimensionS(const std::string &s) {
  return GetDimensionI(StringStore.IndexOf(s.c_str()));
}

std::string DimensionStore::GetTabName(const int i) const {
  return StringStore.GetString(NameDimension[i]);
}

int DimensionStore::GetNumTuple(const int i) const {
  if (NameDimension[i] == -1) {
    return -1;
  }

  return static_cast<int>(DummyDimension[i].size());
}

int DimensionStore::GetTupleI(const int i, const int j) const {
  if (j == 0) {
    return NameDimension[i];
  }
  return DummyDimension[i].at(static_cast<std::size_t>(j - 1));
}

std::string DimensionStore::GetTuple(const int i, const int j) const {
  return StringStore.GetString(GetTupleI(i, j));
}

int DimensionStore::GetHash(const std::string &s) {
  return StringStore.IndexOf(s.c_str());
}

std::string DimensionStore::GetName(const int i) const {
  return StringStore.GetString(i);
}

int DimensionStore::EntryList(const int e, const int k) const {
  return EntryMap[e].at(static_cast<std::size_t>(k - 1));
}

bool DimensionStore::AddEntryList(const int e, const int k, const int j) {
  Assert(static_cast<int>(EntryMap[e].size()) == k - 1, "static_cast<int>(EntryMap[e].size()) == k - 1");
  EntryMap[e].push_back(j);

  // For debugging
  Assert(EntryList(e, k) == j, "EntryList(e, k) == j");
  return true;
}

bool DimensionStore::AddTextList(const int t, const int k, const int j) {
  Assert(static_cast<int>(TextMap[t].size()) == k - 1, "static_cast<int>(TextMap[t].size()) == k - 1");
  TextMap[t].push_back(j);
  return true;
}

int DimensionStore::TextListLength(const int t) const {
  return static_cast<int>(TextMap[t].size());
}

std::string DimensionStore::TextList(const int t, const int k) const {
  Assert(k <= TextListLength(t), "k <= TextListLength(t)");
  return GetName(TextMap[t].at(static_cast<std::size_t>(k - 1)));
}

int DimensionStore::DimensionListLength(const int i) const {
  return static_cast<int>(DummyDimension[i].size());
}

std::string DimensionStore::DimensionList(const int i, const int j) const {
  Assert(j <= DimensionListLength(i), "j <= DimensionListLength(i)");
  return GetName(DummyDimension[i].at(static_cast<std::size_t>(j - 1)));
}

bool DimensionStore::AddSubset(const int subset, const int i, const std::string &s) {
  const int k{GetHash(s)};
  if (k == -1) {
    return false;
  }
  Assert(i == GetDimensionS(s), "i == GetDimensionS(s)");
  return subsetList[subset].AddSubset(i, k);
}

int DimensionStore::GetSubsetTuples(const int subset) const {
  return subsetList[subset].GetCount();
}

int DimensionStore::GetSubset(const int subset, const int i) const {
  return subsetList[subset].GetSubset(i);
}

void VddHelp() {
  std::cout
      << "VDD file Summary\n"
         "--------------------------------------------------------------------\n"
         "[DataBaseName]\n"
         " myveda\n"
         "\n"
         "[Dimensions] cube dimensions\n"
         " long_name tuple_element1 tuple_element2 ...\n"
         "\n"
         "[DataEntries] data for the cube\n"
         " long_name gams_name tuple_element1 tuple_element2 ...\n"
         "\n"
         "[DimensionText] for generating .vde file (only for data in [DataEntries])\n"
         " gams_set tuple_element1 tuple_element2 ...\n"
         "\n"
         "[DimensionTextAll] for generating .vde file (also for data not in [DataEntries])\n"
         " gams_set tuple_element1 tuple_element2 ...\n"
         "\n"
         "[SubSets] for generating .vds file\n"
         " sub_name gams_name tuple_element1 tuple_element2 ...\n"
         "\n"
         "[ParentDimension] defines parent-child structure\n"
         " parent_tab  child_tab1 child_tab2 ...\n"
         "\n"
         "[ParentDimensionTextAll] .vde file definitions with parent-child structure\n"
         "2d_gams_set  parent_tab child_tab\n"
         "2d_gams_set  child_tab parent_tab\n"
         "\n"
         "[ParentSubSets] .vds file definitions with parent-child structure\n"
         "sub_name 2d_gams_set parent_tab child_tab\n"
         "sub_name 2d_gams_set child_tab parent_tab\n"
         "\n"
         "[Options]\n"
         "TupleSeparator \"string\"  use a different separator symbol between tuple elements\n"
         "ShowAllSeparators        don't squeeze unnecessary separators\n"
         "RelaxDimensionAll        relax strict dimensionality checks in DimensionText(All) sections.\n"
         "ValueDim n               if n=2 write PV/DV value pairs for VEDA\n"
         "SetsAllowed dim1 dim2 .. write SetsAllowed specification line to VEDA .vd file\n"
         "Scenario scenarioSet     specify the scenario set; a record with expl text goes to .vde\n"
         "Format veda/csv          specify the format of the data files\n"
         "Not-0 attribute ...      don't write records with zero values for these attributes\n"
         "\n"
         "[SpecialValues]\n"
         "EPS \"string\"             value to be used for EPS\n"
         "INF \"string\"             value to be used for +INF\n"
         "MINF \"string\"            value to be used for -INF\n"
         "NA \"string\"              value to be used for NA\n"
         "UNDEF \"string\"           value to be used for UNDEF\n"
         "--------------------------------------------------------------------\n"
         "\n"
         "<myveda> is usually the application name which will be displayed\n"
         "         on the top of the VEDA splash screen. When a new VEDA database is\n"
         "         created, a new folder with this name will appear:\n"
         "         ...veda\\database\\mayveda_date_time.\n"
         "         Where data and time are the creation time stamp.\n"
         "<tab_name> corresponds to the tabs of your VEDA screen\n"
         "\n"
         "Lines starting with * and empty lines are ignored.\n"
         "Blanks, commas and tabs are delimiters, blanks before and after\n"
         "delimiters are ignored. Quotes around data items are optional.\n"
         "The input data is NOT case sensitive.\n"
         "\n"
         "\n"
         "Example of a Veda Data Definition file:\n"
         "\n"
         "* Transport model\n"
         "\n"
         "[DataBaseName]\n"
         "myveda\n"
         "\n"
         "[Dimensions]\n"
         "* tab-name indices\n"
         "Plants     i\n"
         "Warehouses j\n"
         "Links      ii jj\n"
         "\n"
         "[DataEntries]\n"
         "* veda_attribute gams_name tab1 tab2 ... for gams index 1, 2, ...\n"
         "\"x(i,j) duals\" x.m      i  Warehouses\n"
         "Shipments      x.l      i  j\n"
         "SupplyPrice    supply.m i\n"
         "DemandPrice    demand.m j\n"
         "TransportCost  c        i  j\n"
         "Distance       d        ii jj\n"
         "Supply         a        i\n"
         "Demand         b        j\n"
         "TotalCost      z.l\n"
         "SupplyNodes    i        i\n"
         "DemandNodes    j        j\n"
         "Rate           f\n"
         "\n"
         "[DimensionText]\n"
         "* gams_set tab\n"
         "i  i\n"
         "\n"
         "[DimensionTextAll]\n"
         "* gams_set tab\n"
         "j  j\n"
         "\n"
         "[SubSets]\n"
         "* sub_name gams_name tab\n"
         "i1 ic  Plants  \n"
         "i1 id  i       \n"
         "\n"
         "Notes:\n"
         "The long name from the [Dimensions] section can be used as a macro that\n"
         "  expands to the tuples it defines. E.g. \"Links\" is identical to \"ii jj\".\n"
         "In the [DataEntries] section a literal tuple element can be defined as\n"
         "  /element/.\n"
         "When ValueDim=2, the [DataEntries] section can contain X.LM entries,\n"
         "  indicating both .L and .M needs to written as a pair.\n";
}

void ReportError(const std::string &msg) {
  NumErr++;
  std::cout << "*** " << ShortString(msg) << '\n';
}

void LoadVdd(const std::string &fn) {
  NumErr = 0;
  NumLine = 0;
  AtrPos = 0;
  NumDimension = 0;
  NumDataEntry = 0;
  NumText = 0;

  if (fn.empty()) {
    vddInput = &std::cin;
  } else {
    // An ifstream opens a directory on POSIX systems, Pascal's Reset does not
    std::error_code errorCode;
    if (std::filesystem::is_directory(fn, errorCode)) {
      ReportError("Could not open file: " + fn);
      ReportError("Msg: " + std::string{std::strerror(EISDIR)});
      return;
    }
    vddFile.open(fn);
    if (!vddFile.is_open()) {
      const int errorNumber{errno};
      ReportError("Could not open file: " + fn);
      ReportError("Msg: " + std::string{std::strerror(errorNumber)});
      return;
    }
  }

  NumSubset = 0;

  Section section{Section::NoSection};

  while (GetLine()) {
    GetToken();

    if (utils::sameText(Token, "[Options]")) {
      section = Section::OptionSection;
      continue;
    }
    if (utils::sameText(Token, "[ParentDimension]")) {
      section = Section::ParentDimension;
      continue;
    }
    if (utils::sameText(Token, "[ParentDimensionTextAll]")) {
      section = Section::ParentDimensionTextAll;
      continue;
    }
    if (utils::sameText(Token, "[ParentSubSets]")) {
      section = Section::ParentSubSets;
      continue;
    }
    if (utils::sameText(Token, "[SpecialValues]")) {
      section = Section::SpecialValues;
      continue;
    }
    if (utils::sameText(Token, "[Dimensions]")) {
      section = Section::Dimensions;
      if (NumDimension > 0) {
        ReportError("Multiple Dimensions sections header" + Liner());
      }
      continue;
    }
    if (utils::sameText(Token, "[DataEntries]")) {
      section = Section::DataEntries;
      if (NumDataEntry > 0) {
        ReportError("Multiple DataEntries sections header" + Liner());
      }
      continue;
    }
    if (utils::sameText(Token, "[DataBaseName]")) {
      section = Section::DataBaseName;
      continue;
    }
    if (utils::sameText(Token, "[DimensionText]")) {
      section = Section::DimensionText;
      continue;
    }
    if (utils::sameText(Token, "[DimensionTextAll]")) {
      section = Section::DimensionTextAll;
      continue;
    }
    if (utils::sameText(Token, "[SubSets]")) {
      section = Section::SubSets;
      continue;
    }

    // An if-else chain instead of a switch, so that break and continue act
    // on the line loop like in the Pascal case statement.
    if (section == Section::NoSection) {
      ReportError("Looking for section headers" + Liner());
    }

    else if (section == Section::DataBaseName) {
      VEDAFlavor = Token;
    }

    else if (section == Section::OptionSection) {
      if (utils::sameText(Token, "TupleSeparator")) {
        GetToken();
        options.TupleSeparator = Token;
      } else if (utils::sameText(Token, "ShowAllSeparators")) {
        options.ShowAllSeparators = true;
      } else if (utils::sameText(Token, "RelaxDimensionAll")) {
        options.RelaxDimensionAll = true;
      } else if (utils::sameText(Token, "ValueDim")) {
        GetToken();
        int code{};
        utils::val(Token, options.ValueDim, code);
        if (code != 0) {
          ReportError("ValueDim value not recognized:" + Token + Liner());
        }
        if (options.ValueDim != 1 && options.ValueDim != 2) {
          ReportError("ValueDim value illegal:" + Token + Liner());
        }
      } else if (utils::sameText(Token, "SetsAllowed")) {
        SetsAllowed();
      } else if (utils::sameText(Token, "Scenario")) {
        GetToken();
        options.ScenarioSet = Token;
      } else if (utils::sameText(Token, "format")) {
        GetToken();
        if (utils::sameText(Token, "csv")) {
          options.format = Format::FormatCSV;
        } else if (utils::sameText(Token, "veda")) {
          options.format = Format::FormatVeda;
        } else {
          ReportError("format option needs csv or veda as argument");
        }
      } else if (utils::sameText(Token, "not-0")) {
        while (GetToken()) {
          SuppressZero.Add(Token.c_str(), Token.length());
        }
      } else {
        ReportError("Unexpected option:" + Token + Liner());
        continue;
      }
    }

    else if (section == Section::ParentDimension) {
      // Single line of: parenttab child1tab child2tab ...
      if (!CheckParent()) {
        continue;
      }
      CheckChildren();
    }

    else if (section == Section::ParentDimensionTextAll) {
      if (Token.empty()) {
        continue;
      }

      // Format: 2d_gams_set parent/child parent/child
      NumParentDimensionTextSets++;

      ParentChildSet &parentChildSet{ParentDimensionText[NumParentDimensionTextSets]};
      parentChildSet.GamsSetName = Token;
      GetToken();

      if (!StoreDimensionTextSet(parentChildSet.Index1)) {
        continue;
      }
      if (!StoreDimensionTextSet(parentChildSet.Index2)) {
        continue;
      }
    }

    else if (section == Section::SpecialValues) {
      if (utils::sameText(Token, "EPS")) {
        ReadSpecialValueMapping(sv_valeps);
      } else if (utils::sameText(Token, "INF")) {
        ReadSpecialValueMapping(sv_valpin);
      } else if (utils::sameText(Token, "MINF")) {
        ReadSpecialValueMapping(sv_valmin);
      } else if (utils::sameText(Token, "NA")) {
        ReadSpecialValueMapping(sv_valna);
      } else if (utils::sameText(Token, "UNDEF")) {
        ReadSpecialValueMapping(sv_valund);
      } else {
        ReportError("Unexpected token:" + Token + Liner());
      }
    }

    else if (section == Section::Dimensions) {
      if (NumDimension >= MaxDimension) {
        ReportError("Too many dimensions, max = " + std::to_string(MaxDimension) + Liner());
        continue;
      }

      // Never fails: AddName returns the index of a name that is already
      // stored instead of -1, in the Delphi version as well.
      if (!dimensionStore.AddNewTab(Token, NumDimension + 1)) {
        ReportError("Dimension name " + Token + " not unique" + Liner());
        continue;
      }

      NumDimension++;

      while (true) {
        GetToken();

        if (Token.empty()) {
          break;
        }

        if (!dimensionStore.AddNewTupleIndex(Token, NumDimension)) {
          ReportError("Short Dimension name " + Token + " not unique" + Liner());
          continue;
        }
      }

      // If only the long name is given, create a single tuple
      // element of the form name_
      if (dimensionStore.GetNumTuple(NumDimension) == 0) {
        const std::string tmp1{dimensionStore.GetTabName(NumDimension) + '_'};
        if (!dimensionStore.AddNewTupleIndex(tmp1, NumDimension)) {
          ReportError("Short Dimension name " + tmp1 + " not unique" + Liner());
          continue;
        }
      }

      // This is a somewhat unfortunate place to do this
      // as we possibly check over and over again.
      if (AtrPos == 0) {
        AtrPos = dimensionStore.GetDimensionS(AtrDimension);
      }
    }

    else if (section == Section::DataEntries) {
      if (NumDataEntry >= MaxDataEntry) {
        ReportError("Too many dateentries, max = " + std::to_string(MaxDataEntry) + Liner());
        continue;
      }

      NumDataEntry++;
      // Any problem with casing if same names?
      AtrName[NumDataEntry] = String63(Token);
      GetToken();
      if (Token.empty()) {
        ReportError("Missing GDX name" + Liner());
      }
      const std::size_t dotPosition{Pos('.', Token)};
      if (dotPosition == 0) {
        GamsName[NumDataEntry] = String63(Token);
        GamsSuff[NumDataEntry] = 0;
      } else {
        GamsName[NumDataEntry] = String63(Token.substr(0, dotPosition - 1));
        const int suffix{FindSuff(CopyFrom(Token, dotPosition + 1))};
        GamsSuff[NumDataEntry] = suffix;
        if (suffix == 0) {
          ReportError("Unknown GDX suffix" + Liner());
        }
      }

      int i{};
      while (GetExpandedToken()) {
        if (IsLiteral(Token)) {
          if (NumLiteral == MaxLiteral) {
            // Reported once; Delphi then writes past the end of LiteralPool
            ReportError("Too many literals");
          }
          NumLiteral++;
          LiteralPool.push_back(CleanLiteral(Token));
          i++;
          dimensionStore.AddEntryList(NumDataEntry, i, -NumLiteral);
        } else {
          const int j{dimensionStore.GetHash(Token)};
          if (j == -1) {
            ReportError("Unknown Dummy Dimension " + Token + Liner());
          } else {
            bool skip{};
            for (int k{1}; k <= i; k++) {
              if (j == dimensionStore.EntryList(NumDataEntry, k)) {
                skip = true;
              }
            }
            if (skip) {
              ReportError("The dummy argument " + Token + " is not unique" + Liner());
            } else {
              i++;
              dimensionStore.AddEntryList(NumDataEntry, i, j);
            }
          }
        }
      }

      GamsDim[NumDataEntry] = i;
    }

    else if (section == Section::DimensionText || section == Section::DimensionTextAll) {
      if (NumText >= MaxText) {
        ReportError("Too many text entries, max = " + std::to_string(MaxText) + Liner());
        continue;
      }
      NumText++;
      GamsText[NumText] = String63(Token);
      ExpandMap[NumText] = section == Section::DimensionTextAll;
      int i{};
      while (true) {
        GetExpandedToken();
        if (Token.empty()) {
          break;
        }
        const int j{dimensionStore.GetHash(Token)};
        if (j == -1) {
          ReportError("Dummy entry " + Token + " unknown" + Liner());
          break;
        }
        i++;
        dimensionStore.AddTextList(NumText, i, j);
      }
      if (i == 0) {
        ReportError("Dummy text missing" + Liner());
      }
    }

    else if (section == Section::SubSets || section == Section::ParentSubSets) {
      // From an email by Alex:
      //
      //   [SubSets]
      //   sub1 gams1  dd         --> "DayHours","sub1","mo."
      //   sub1 gams2  hh         --> "DayHours","sub1",".0am-8am"
      //   sub1 gams3  dd hh      --> "DayHours","sub1","mo.0am-8am"
      //   sub1 gams4  hh dd      --> "DayHours","sub1","mo.0am-8am"
      //
      // This means we need to store a list.
      if (NumSubset >= MaxSubset) {
        ReportError("Too many subset definitions max=" + std::to_string(MaxSubset) + Liner());
        continue;
      }
      NumSubset++;

      if (section == Section::ParentSubSets && Parent == -1) {
        ReportError("[ParentDimension] must come before [ParentSubSets]" + Liner());
        continue;
      }

      // subset_name gams_name tab_name
      // First token: subset
      const std::string tmp1{Token};
      GetToken();

      // Second token: gams_name
      const std::string tmp2{Token};
      if (tmp2.empty()) {
        ReportError("Missing gams name" + Liner());
        continue;
      }
      GetExpandedToken();

      // Tab name or first tuple element
      const std::string tmp3{Token};
      if (tmp3.empty()) {
        ReportError("Missing dimension name" + Liner());
        continue;
      }
      int i{dimensionStore.GetDimensionS(tmp3)};
      if (i == 0) {
        ReportError("Unknown dimension " + tmp3 + Liner());
        continue;
      }
      if (i == AtrPos) {
        ReportError("Cannot define subsets for " + tmp3 + Liner());
        continue;
      }

      // EK: store in list
      if (section == Section::SubSets) {
        dimensionStore.AddSubset(NumSubset, i, tmp3);
        while (true) {
          GetExpandedToken();
          if (Token.empty()) {
            break;
          }

          const int j{dimensionStore.GetDimensionS(Token)};
          if (j != i) {
            ReportError("Tuple in subset definition does not match previous one, " + tmp1 + Liner());
            break;
          }

          if (!dimensionStore.AddSubset(NumSubset, j, Token)) {
            ReportError("Error in subsets, token=" + Token + Liner());
            break;
          }
        }
      }

      if (section == Section::ParentSubSets) {
        GetExpandedToken();
        const std::string tmp4{Token};
        if (tmp4.empty()) {
          ReportError("Additional token expected for subset " + tmp1);
          // Stops reading the file, like the Delphi version
          break;
        }
        i = dimensionStore.GetDimensionS(tmp4);
        if (i == 0) {
          ReportError("Unknown dimension " + tmp4 + Liner());
          continue;
        }

        std::string child;
        if (i == Parent) {
          ParentOfSubset[NumSubset] = SubsetType::ParentIsIndex2;
          child = tmp3;
        } else {
          ParentOfSubset[NumSubset] = SubsetType::ParentIsIndex1;
          child = tmp4;
        }
        const int childNo{dimensionStore.GetDimensionS(child)};
        Assert(childNo != 0, "childNo != 0");
        if (!dimensionStore.AddSubset(NumSubset, childNo, child)) {
          ReportError("Error in subsets, token=" + Token + Liner());
          // Stops reading the file, like the Delphi version
          break;
        }
      } else {
        ParentOfSubset[NumSubset] = SubsetType::NoParent;
      }

      Subset[NumSubset] = tmp1;
      GamsSubset[NumSubset] = String63(tmp2);
      NextSubset[NumSubset] = 0;
      NextSet[NumSubset] = 0;
      if (DimSubset[i] == 0) {
        // All new - done
        DimSubset[i] = NumSubset;
        continue;
      }

      int j{DimSubset[i]};
      bool isNewSubset{};
      while (!utils::sameText(Subset[j], tmp1)) {
        if (NextSet[j] == 0) {
          // New subset: link new set
          NextSet[NumSubset] = DimSubset[i];
          DimSubset[i] = NumSubset;
          isNewSubset = true;
          break;
        }
        j = NextSet[j];
      }

      if (!isNewSubset) {
        // Add a gams entry for subset
        NextSubset[NumSubset] = NextSubset[j];
        NextSubset[j] = NumSubset;
      }
    }
  }

  if (AtrPos == 0) {
    ReportError("Dummy for " + AtrDimension + " not found");
  }
}

void DumpVdd(std::ostream &f) {
  f << "* Dimensions  = " << NumDimension << '\n'
    << "* DataEntries = " << NumDataEntry << '\n'
    << "* TextEntries = " << NumText << '\n'
    << "* SubSets     = " << NumSubset << '\n'
    << "* Attribute   = " << AtrPos << '\n'
    << "* Errors      = " << NumErr << '\n'
    << '\n'
    << "[Dimensions]\n"
    << '\n';
  for (int i{1}; i <= NumDimension; i++) {
    std::string s{dimensionStore.GetTabName(i)};
    f << "   " << s << Blanks(15 - Length(s));
    for (int j{1}; j <= dimensionStore.GetNumTuple(i); j++) {
      s = dimensionStore.GetTuple(i, j);
      f << Blanks(15 - Length(s)) << '"' << s << '"';
    }
    f << '\n';
  }
  f << '\n';

  f << "[DataEntries]\n"
    << '\n';
  for (int i{1}; i <= NumDataEntry; i++) {
    std::string tmp{GamsName[i]};
    if (GamsSuff[i] != 0) {
      tmp += '.' + NameSuff[GamsSuff[i]];
    }

    f << "   \"" << AtrName[i] << '"' << Blanks(15 - Length(AtrName[i])) << tmp << Blanks(15 - Length(tmp));
    for (int j{1}; j <= GamsDim[i]; j++) {
      const int k{dimensionStore.EntryList(i, j)};
      if (k < 0) {
        // This is a literal
        f << "  /" << LiteralPool.at(static_cast<std::size_t>(-k - 1)) << '/';
      } else {
        f << "  \"" << dimensionStore.GetName(k) << '"';
      }
    }
    f << '\n';
  }
  f << '\n';

  f << "[ParentDimension]\n"
    << '\n';
  if (Parent != -1) {
    f << "   " << dimensionStore.GetTabName(Parent);
    for (int i{1}; i <= NumChildren; i++) {
      f << ' ' << dimensionStore.GetTabName(Children[i]);
    }
    f << '\n';
  }
  f << '\n';

  f << "[DimensionText]\n"
    << '\n';
  for (int i{1}; i <= NumText; i++) {
    if (!ExpandMap[i]) {
      f << "   " << GamsText[i] << Blanks(15 - Length(GamsText[i]));
      for (int j{1}; j <= dimensionStore.TextListLength(i); j++) {
        f << '"' << dimensionStore.TextList(i, j) << "\" ";
      }
      f << '\n';
    }
  }

  f << '\n'
    << "[DimensionTextAll]\n"
    << '\n';
  for (int i{1}; i <= NumText; i++) {
    if (ExpandMap[i]) {
      f << "   " << GamsText[i] << Blanks(15 - Length(GamsText[i]));
      for (int j{1}; j <= dimensionStore.TextListLength(i); j++) {
        f << '"' << dimensionStore.TextList(i, j) << "\" ";
      }
      f << '\n';
    }
  }

  f << '\n'
    << "[ParentDimensionTextAll]\n"
    << '\n';
  for (int i{1}; i <= NumParentDimensionTextSets; i++) {
    // A tab that is missing or not declared has the number 0. Delphi reads
    // outside of NameDimension for it, the port writes an empty name.
    const auto tabName = [](const int dimension) {
      return dimension == 0 ? std::string{} : dimensionStore.GetTabName(dimension);
    };
    f << "   " << ParentDimensionText[i].GamsSetName
      << ' ' << tabName(ParentDimensionText[i].Index1)
      << ' ' << tabName(ParentDimensionText[i].Index2)
      << '\n';
  }

  f << '\n'
    << "[SubSets]\n"
    << '\n';
  for (int i{1}; i <= NumDimension; i++) {
    if (DimSubset[i] == 0) {
      continue;
    }
    int j{DimSubset[i]};
    do {
      int k{j};
      do {
        if (ParentOfSubset[k] == SubsetType::NoParent) {
          f << "   \"" << Subset[k] << '"' << Blanks(15 - Length(Subset[k]))
            << GamsSubset[k] << Blanks(15 - Length(GamsSubset[k]));
          for (int jj{1}; jj <= dimensionStore.GetSubsetTuples(k); jj++) {
            f << '"' << dimensionStore.GetName(dimensionStore.GetSubset(k, jj)) << "\" ";
          }
          f << '\n';
        }
        k = NextSubset[k];
      } while (k != 0);
      j = NextSet[j];
    } while (j != 0);
  }

  f << '\n'
    << "[ParentSubSets]\n"
    << '\n';
  for (int i{1}; i <= NumDimension; i++) {
    if (DimSubset[i] == 0) {
      continue;
    }
    int j{DimSubset[i]};
    do {
      int k{j};
      do {
        if (ParentOfSubset[k] != SubsetType::NoParent) {
          f << "   \"" << Subset[k] << '"' << Blanks(15 - Length(Subset[k]))
            << GamsSubset[k] << Blanks(15 - Length(GamsSubset[k]));
          if (ParentOfSubset[k] == SubsetType::ParentIsIndex1) {
            f << '"' << dimensionStore.GetTabName(Parent) << "\" ";
          }
          f << '"' << dimensionStore.GetName(dimensionStore.GetSubset(k, 1)) << "\" ";
          if (ParentOfSubset[k] == SubsetType::ParentIsIndex2) {
            f << '"' << dimensionStore.GetTabName(Parent) << "\" ";
          }
          f << '\n';
        }
        k = NextSubset[k];
      } while (k != 0);
      j = NextSet[j];
    } while (j != 0);
  }

  f << '\n'
    << "[Options]\n"
    << "TupleSeparator \"" << options.TupleSeparator << "\"\n";
  if (options.ShowAllSeparators) {
    f << "ShowAllSeparators\n";
  }
  if (options.ValueDim == 2) {
    f << "ValueDim 2\n";
  }
  if (options.SetsAllowedFlag) {
    f << "SetsAllowed";
  }
  for (int i{1}; i <= NumDimension; i++) {
    if (options.SetsAllowed[i]) {
      f << ' ' << dimensionStore.GetTabName(i);
    }
  }
  f << '\n';
  if (options.RelaxDimensionAll) {
    f << "RelaxDimensionAll\n";
  }
  f << '\n';
  for (int i{}; i < SuppressZero.Count(); i++) {
    f << "Not-0 " << SuppressZero.GetString(i) << '\n';
  }
}

} // namespace gdx2veda
