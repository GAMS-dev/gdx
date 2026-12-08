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

#include "gdx2veda.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <string_view>

#include "gdlib/strutilx.hpp"
#include "gdlib/utils.hpp"
#include "library/common.hpp"

// GDX library interface
#include "generated/gdxcc.h"

namespace gdx2veda {

namespace {

// YYYY-MM-DD, ISO format
constexpr const char *BuildVersion{"2005-10-07"};

// Buffer for strings returned by the GDX library
using GdxString = std::array<char, GMS_SSSIZE>;

// Store the UELs, indexed by UEL number
std::vector<std::string> Uels;
OneBasedArray<std::string, MaxDimension> DataLine;

Projection projection;
std::string ParentField;

std::ofstream f, g;

std::string RunId, FnVdd, FnVeda, FnVedaH, FnVde, FnVds, FnGdx;

gdxHandle_t PGX{};
gdxStrIndex_t Elements{};
gdxStrIndexPtrs_t ElementsPtrs{};
gdxValues_t Values{};
gdxUelIndex_t Indices{};
Tuple MappedIndices;
int First{};

int NodeNr{}, NrRecs{}, SyType{}, SyNr{}, NrSy{}, NrUel{}, ElemCount{}, SyDim{}, MaxSyDim{}, SyDimMapped{},
    Cnt{}, Cnt1{}, CntTxt{}, CntSub{}, L{}, iDummy{}, rc{};
std::string SyText, SyName;
bool VedaLine{};
// Empty strings are different for VEDA and CSV files
std::string Filler;

DataLineMapping dataLineMapping;
OneBasedArray<int, MaxText> TextDim;
Tuple IndexMapping;

gdxSVals_t SpecialValues{};
OneBasedArray<int, GMS_MAX_INDEX_DIM> LiteralFilter;

// Pascal's Round rounds halfway cases to even, like std::nearbyint with the
// default rounding mode
int Round(const double v) {
  return static_cast<int>(std::nearbyint(v));
}

// The string in quotes, as a Pascal short string
std::string Quoted(const std::string &s, const char quote) {
  std::string result{quote};
  result += s;
  result += quote;
  return ShortString(result);
}

std::string StripExt(const std::string &fln) {
  std::string result{fln};
  const std::string ext{gdlib::strutilx::ExtractFileExtEx(fln)};
  if (!ext.empty()) {
    result.erase(result.length() - ext.length());
  }
  return result;
}

std::string DQuotedStr(const std::string &s) {
  std::string result;
  for (const char c : s) {
    if (c == '"') {
      result += '"';
    }
    result += c;
  }
  return ShortString('"' + ShortString(result) + '"');
}

void WriteHeader(std::ostream &stream, const std::string &key, const std::string &value) {
  switch (options.format) {
  case Format::FormatCSV:
    stream << DQuotedStr(key) << ',' << DQuotedStr(value) << '\n';
    break;
  case Format::FormatVeda:
    stream << '*' << std::setw(17) << key << "- " << ShortString(value) << '\n';
    break;
  }
}

void ShortHelp(const library::AuditLine &auditLine) {
  std::cout << '\n'
            << auditLine.getAuditLine() << '\n'
            << '\n'
            << '\n'
            << ">gdx2veda gdx vdd [run]\n"
               "\n"
               "   gdx  GAMS GDX file\n"
               "   vdd  VEDA Data Definition file\n"
               "   run  VEDA Run identifier (optional)\n"
               "\n"
               "The VEDA data file name and run identifier are either taken from the gdx file name\n"
               "or specified with the run name. Use \"token with blanks\" if needed.\n"
               "\n"
               ">gdx2veda mygdx    //  will dump the gdx symbols\n"
               ">gdx2veda          //  prints this message\n"
               ">gdx2veda --help   //  prints more detailed help message\n"
               "\n"
               "Add .csv to the run name to write in csv format\n"
               "\n";
}

// WriteDataLine and WriteVedaLine append to the line instead of writing to the
// stream: many small writes to an ofstream are slow with MSVC, which locks the
// file for each of them
void WriteDataLine(std::string &line) {
  for (int i{1}; i <= MaxSyDim + 2; i++) {
    line += DataLine[i];
    line += ',';
  }
}

void WriteVedaLine(std::string &line) {
  for (int i{1}; i <= NumDimension; i++) {
    line += DataLine[i];
    line += ',';
  }
}

void GetSpecialValues() {
  gdxResetSpecialValues(PGX);
  gdxGetSpecialValues(PGX, SpecialValues);
}

gdxSpecValue SpecialValueOf(const double v) {
  for (int i{sv_valund}; i <= sv_valeps; i++) {
    if (v == SpecialValues[i]) {
      return static_cast<gdxSpecValue>(i);
    }
  }
  return sv_normal;
}

bool IsASpecialValue(const double v, std::string &mappedValue, bool &isAString) {
  const gdxSpecValue spv{SpecialValueOf(v)};

  if (spv == sv_normal) {
    return false;
  }

  mappedValue = SpecialValueMapping.at(spv);
  isAString = SpecialValueIsString.at(spv);
  return true;
}

void WriteValue(std::string &line, const double v) {
  std::string mappedValue;
  bool isAString{};
  if (IsASpecialValue(v, mappedValue, isAString)) {
    if (isAString) {
      line += ShortString('"' + mappedValue + '"');
    } else {
      line += mappedValue;
    }
  } else {
    line += gdlib::strutilx::DblToStr(v);
  }
}

std::string WritePV(const char sepChar) {
  if (options.ValueDim == 2) {
    return std::string{"PV"} + sepChar + "DV";
  }
  return "PV";
}

std::string GetSymbolName(const int symbolNumber, int &dimension, int &type) {
  GdxString name{};
  gdxSymbolInfo(PGX, symbolNumber, name.data(), &dimension, &type);
  return name.data();
}

std::string GetSymbolText(const int symbolNumber, int &recordCount, int &userInfo) {
  GdxString text{};
  gdxSymbolInfoX(PGX, symbolNumber, &recordCount, &userInfo, text.data());
  return text.data();
}

std::string GetElemText(const int textNumber, int &node) {
  GdxString text{};
  gdxGetElemText(PGX, textNumber, text.data(), &node);
  return text.data();
}

bool CheckParentDimensionText() {
  if (Parent == -1 && NumParentDimensionTextSets == 0) {
    return true;
  }

  if (Parent == -1) {
    ReportError("No parent defined (use [ParentDimension])");
    return false;
  }

  for (int i{1}; i <= NumParentDimensionTextSets; i++) {
    ParentChildSet &parentChildSet{ParentDimensionText[i]};
    const std::string &gamsSet{parentChildSet.GamsSetName};

    const auto checkChildren = [&](const int index) {
      for (int j{1}; j <= NumChildren; j++) {
        if (index == Children[j]) {
          parentChildSet.Child = index;
          return true;
        }
      }
      ReportError("No child dimension in [ParentDimensionTextAll] for set " + gamsSet);
      return false;
    };

    // Check if set exists and is two dimensional
    int symbolNumber{};
    if (gdxFindSymbol(PGX, gamsSet.c_str(), &symbolNumber) == 0) {
      ReportError("Could not find " + gamsSet + " in GDX file");
      return false;
    }
    int symbolDimension{}, symbolType{};
    GdxString symbolName{};
    if (gdxSymbolInfo(PGX, symbolNumber, symbolName.data(), &symbolDimension, &symbolType) == 0) {
      ReportError("GDXSymbolInfo failed on " + gamsSet);
      return false;
    }
    if (symbolType != dt_set) {
      ReportError("Set " + gamsSet + " is not a set in the GDX file");
      return false;
    }
    if (symbolDimension != 2) {
      ReportError("Set  " + gamsSet + " is not a 2 dimensional set");
      return false;
    }

    // Check if child dimensions are not also used in
    // TextDimension or TextDimensionAll
    if (parentChildSet.Index1 == Parent) {
      if (!checkChildren(parentChildSet.Index2)) {
        return false;
      }
    } else if (parentChildSet.Index2 == Parent) {
      if (!checkChildren(parentChildSet.Index1)) {
        return false;
      }
    } else {
      ReportError("No parent found in [ParentDimensionTextAll]");
    }

    const std::string childDimension{dimensionStore.GetTabName(parentChildSet.Child)};

    for (int j{1}; j <= NumText; j++) {
      // The Delphi version compares with the last entry in every iteration
      if (utils::sameText(childDimension, GamsText[NumText])) {
        ReportError("Tab " + childDimension + " cannot be used both in [DimensionText(ALL)] and [ParentDimensionTextALL]");
        return false;
      }
    }
  }
  return true;
}

std::string FormIndices(const Tuple &x, const int n) {
  bool justWroteSymbol{};
  std::string s{'"'};
  for (int k{1}; k <= n; k++) {
    std::string symbol;
    const int uel{x[k]};
    if (uel != 0) {
      symbol = Uels.at(static_cast<std::size_t>(uel));
    }

    if (k > 1 && (options.ShowAllSeparators || (justWroteSymbol && !symbol.empty()))) {
      s += options.TupleSeparator;
      justWroteSymbol = false;
    }

    if (!symbol.empty()) {
      s += symbol;
      justWroteSymbol = true;
    }
  }
  s += '"';
  return ShortString(s);
}

void CheckLiterals() {
  LiteralUel.assign(LiteralPool.size(), 0);
  for (std::size_t i{}; i < LiteralPool.size(); i++) {
    int en{}, uMap{};
    if (gdxUMFindUEL(PGX, LiteralPool[i].c_str(), &en, &uMap) == 0) {
      ReportError("Literal " + LiteralPool[i] + " not a valid UEL in GDX file");
      en = -1;
    }
    LiteralUel[i] = en;
  }
}

bool CheckLiteralFilter(const gdxUelIndex_t &indices, const int n) {
  if (NumLiteral == 0) {
    return true;
  }
  for (int k{1}; k <= n; k++) {
    if (LiteralFilter[k] == -1) {
      continue;
    }
    if (indices[k - 1] != LiteralFilter[k]) {
      return false;
    }
  }
  return true;
}

void WriteScenario(std::ostream &stream, const std::string &scenarioSet) {
  const std::string runIdx{StripExt(RunId)};

  // Find set scenario set
  if (gdxFindSymbol(PGX, scenarioSet.c_str(), &SyNr) == 0) {
    ReportError("Could not find " + scenarioSet + " in GDX file");
    return;
  }

  // Make sure this is a one dimensional set
  GdxString name{};
  if (gdxSymbolInfo(PGX, SyNr, name.data(), &SyDim, &SyType) == 0) {
    ReportError("GDXSymbolInfo failed on " + scenarioSet);
    return;
  }
  SyName = name.data();
  if (SyType != dt_set) {
    ReportError("Set " + scenarioSet + " is not a set in the GDX file");
    return;
  }
  if (SyDim != 1) {
    ReportError("Set  " + scenarioSet + " is not a 1 dimensional set");
    return;
  }

  // Search for element with name = runid
  gdxDataReadStrStart(PGX, SyNr, &NrRecs);
  while (gdxDataReadStr(PGX, ElementsPtrs, Values, &First) != 0) {
    if (utils::sameText(Elements[0], runIdx)) {
      // Found, get explanatory text
      const std::string nodeStr{GetElemText(Round(Values[GMS_VAL_LEVEL]), NodeNr)};
      std::string record{R"("Scenario","-",")"};
      record += runIdx;
      record += R"(",")";
      record += nodeStr;
      record += '"';
      stream << ShortString(record) << '\n';
      return;
    }
  }

  ReportError("Missing element " + runIdx + " in set " + scenarioSet);
}

double SpecialValueCheck(const double d) {
  const gdxSpecValue xsv{SpecialValueOf(d)};
  if (xsv == sv_normal) {
    return d;
  }
  if (SpecialValueIsZero.at(xsv)) {
    return 0.0;
  }
  return d;
}

bool OpenFile(std::ofstream &stream, const std::string &fileName, const std::string &reportedFileName) {
  stream.open(fileName);
  if (!stream.is_open()) {
    const int errorNumber{errno};
    ReportError("Could not open file: " + reportedFileName);
    ReportError("Msg: " + std::string{std::strerror(errorNumber)});
    return false;
  }
  return true;
}

// Closes the stream and reports a failed write or close. The Delphi version
// stops with an I/O error in this case.
bool CloseFile(std::ofstream &stream, const std::string &fileName) {
  stream.close();
  if (stream.fail()) {
    ReportError("Could not write file: " + fileName);
    return false;
  }
  return true;
}

std::string_view DataText(const int type) {
  switch (type) {
  case dt_set:
    return "Set ";
  case dt_par:
    return "Par ";
  case dt_var:
    return "Var ";
  case dt_equ:
    return "Equ ";
  default:
    return "";
  }
}

// Copies the changed index positions of the record into the data line. For a
// scalar, First is 0 and the Delphi version reads Elements[0], which lies
// outside of the array and is empty, so the name column becomes "".
void SetDataLineElements() {
  for (int i{First}; i <= SyDim; i++) {
    DataLine[i + 2] = ShortString('"' + (i >= 1 ? std::string{Elements[i - 1]} : std::string{}) + '"');
  }
}

// gdx2veda <gdx>: dump all symbols to a CSV file
int DumpGdx() {
  Cnt = 0;
  Cnt1 = 0;
  FnVeda = gdlib::strutilx::ChangeFileExtEx(FnGdx, ".csv");
  std::cout << '\n'
            << "Content of GDX " << FnGdx << " dump written to " << FnVeda << '\n'
            << '\n'
            << "Num Typ Dim Count  Name\n";
  MaxSyDim = 0;
  for (int n{1}; n <= NrSy; n++) {
    SyName = GetSymbolName(n, SyDim, SyType);
    MaxSyDim = std::max(SyDim, MaxSyDim);
    SyText = GetSymbolText(n, ElemCount, iDummy);
    // Write(' ':12 - Length(SyName)): Abs of the width, at least one blank
    const int padding{std::max(std::abs(12 - static_cast<int>(SyName.length())), 1)};
    std::cout << std::setw(3) << n << ' ' << DataText(SyType) << std::setw(3) << SyDim << std::setw(6) << ElemCount
              << "  " << SyName << std::string(static_cast<std::size_t>(padding), ' ')
              << SyText << '\n';
    if (SyType == dt_var || SyType == dt_equ) {
      Cnt1 += MaxSuff * ElemCount;
    } else {
      Cnt1 += ElemCount;
    }
    Cnt += ElemCount;
  }
  std::cout << std::setw(17) << Cnt << "  GDX record count\n"
            << std::setw(17) << Cnt1 + 1 << "  CSV record count (including header)\n";

  f.open(FnVeda);
  if (!f.is_open()) {
    const int errorNumber{errno};
    ReportError("Could not open file: " + FnVeda);
    ReportError("Msg: " + std::string{std::strerror(errorNumber)});
    return 1;
  }

  // Each record is collected in line and written at once, see WriteDataLine
  std::string line;
  const auto writeLine = [&line] {
    f.write(line.data(), static_cast<std::streamsize>(line.size()));
  };

  DataLine[1] = '"' + gdlib::strutilx::ExtractFileNameEx(FnGdx) + '"';
  DataLine[2] = "\"Name\"";
  for (int i{1}; i <= MaxSyDim; i++) {
    DataLine[i + 2] = "\"Index " + std::to_string(i) + '"';
  }
  WriteDataLine(line);
  line += "\"Value\",\"Text\"\n";
  writeLine();

  for (SyNr = 1; SyNr <= NrSy; SyNr++) {
    SyName = GetSymbolName(SyNr, SyDim, SyType);
    SyText = GetSymbolText(SyNr, ElemCount, iDummy);

    for (int i{3}; i <= MaxSyDim + 2; i++) {
      DataLine[i].clear();
    }

    switch (SyType) {
    case dt_set:
      DataLine[2] = '"' + SyName + '"';
      gdxDataReadStrStart(PGX, SyNr, &NrRecs);
      while (gdxDataReadStr(PGX, ElementsPtrs, Values, &First) != 0) {
        SetDataLineElements();
        line.clear();
        WriteDataLine(line);
        const int nn{Round(Values[GMS_VAL_LEVEL])};
        line += std::to_string(nn);
        if (nn != 0) {
          line += ",\"";
          line += GetElemText(nn, NodeNr);
          line += '"';
        }
        line += '\n';
        writeLine();
      }
      break;

    case dt_par:
      DataLine[2] = '"' + SyName + '"';
      gdxDataReadStrStart(PGX, SyNr, &NrRecs);
      while (gdxDataReadStr(PGX, ElementsPtrs, Values, &First) != 0) {
        SetDataLineElements();
        line.clear();
        WriteDataLine(line);
        WriteValue(line, Values[GMS_VAL_LEVEL]);
        line += '\n';
        writeLine();
      }
      break;

    case dt_var:
    case dt_equ:
      gdxDataReadStrStart(PGX, SyNr, &NrRecs);
      while (gdxDataReadStr(PGX, ElementsPtrs, Values, &First) != 0) {
        SetDataLineElements();
        for (int i{1}; i <= MaxSuff; i++) {
          DataLine[2] = ShortString('"' + SyName + '.' + NameSuff[i] + '"');
          line.clear();
          WriteDataLine(line);
          // The suffix lm writes the scale
          WriteValue(line, Values[i - 1]);
          line += '\n';
          writeLine();
        }
      }
      break;

    default:
      break;
    }
  }
  const bool written{CloseFile(f, FnVeda)};
  gdxClose(PGX);
  gdxFree(&PGX);
  return written ? 0 : 1;
}

} // namespace

void DataLineMapping::Clear() {
  for (int i{1}; i <= MaxDimension; i++) {
    v[i].clear();
  }
}

// Need to set length according to dimension.
void DataLineMapping::Insert(const int dimension, const int tupleIndex, const int entryIndex) {
  int n{dimensionStore.GetNumTuple(dimension)};
  if (n == 0) {
    n = 1;
  }

  if (v[dimension].empty()) {
    v[dimension].assign(static_cast<std::size_t>(n), 0);
  }

  Assert(tupleIndex <= n, "tupleIndex <= n");
  Assert(tupleIndex > 0, "tupleIndex > 0");
  v[dimension].at(static_cast<std::size_t>(tupleIndex - 1)) = entryIndex;
}

void DataLineMapping::WriteDataLines(const gdxUelIndex_t &indices) {
  for (int i{1}; i <= MaxDimension; i++) {
    Tuple x;

    int k{dimensionStore.GetNumTuple(i)};
    if (k == 0) {
      k = 1;
    }

    if (v[i].empty()) {
      continue;
    }

    bool justWroteSymbol{};
    std::string s{'"'};
    for (int j{1}; j <= k; j++) {
      const int e{v[i].at(static_cast<std::size_t>(j - 1))};
      int uel{};
      std::string symbol;
      if (e != 0) {
        uel = indices[e - 1];
        symbol = Uels.at(static_cast<std::size_t>(uel));
      }
      if (j > 1 && (options.ShowAllSeparators || (justWroteSymbol && !symbol.empty()))) {
        s += options.TupleSeparator;
        justWroteSymbol = false;
      }
      if (!symbol.empty()) {
        s += symbol;
        justWroteSymbol = true;
      }
      x[j] = uel;
    }
    s += '"';

    DataLine[i] = ShortString(s);
    projection.AddUel(i, x, k, 0);
  }
}

std::string HashTuple::Encode(const Tuple &x, const int n) {
  std::string s;
  s.reserve(4 * static_cast<std::size_t>(n));
  for (int i{1}; i <= n; i++) {
    // Little-endian bytes of the 32 bit integer, like Delphi's Move on x86
    const auto value{static_cast<std::uint32_t>(x[i])};
    for (unsigned byte{}; byte < 4U; byte++) {
      s += static_cast<char>((value >> (8U * byte)) & 0xFFU);
    }
  }
  return s;
}

Tuple HashTuple::Decode(const std::string &s, int &n) {
  Assert(s.length() % 4 == 0, "s.length() % 4 == 0");
  n = static_cast<int>(s.length() / 4);
  Tuple x;
  for (int i{1}; i <= n; i++) {
    std::uint32_t value{};
    for (std::size_t byte{}; byte < 4; byte++) {
      value |= static_cast<std::uint32_t>(static_cast<unsigned char>(s.at((4 * static_cast<std::size_t>(i - 1)) + byte))) << (8U * byte);
    }
    x[i] = static_cast<std::int32_t>(value);
  }
  return x;
}

// StrUCmp from gdlib's strutilx.pas: compare the bytes with 'a'..'z' upcased
int HashTuple::Compare(const std::string &s1, const std::string &s2) {
  const auto upCase = [](const char c) {
    const auto byte{static_cast<unsigned char>(c)};
    return byte >= 'a' && byte <= 'z' ? byte - ('a' - 'A') : static_cast<int>(byte);
  };
  const std::size_t length{std::min(s1.length(), s2.length())};
  for (std::size_t k{}; k < length; k++) {
    const int result{upCase(s1.at(k)) - upCase(s2.at(k))};
    if (result != 0) {
      return result;
    }
  }
  return static_cast<int>(s1.length()) - static_cast<int>(s2.length());
}

// The key at a position of the sort map
const std::string &HashTuple::SortedKey(const int position) const {
  return keys.at(static_cast<std::size_t>(sortMap.at(static_cast<std::size_t>(position))));
}

// TXStrHashList.Sort's QuickSort from gdlib's strhash.pas. It recurses into
// the smaller part only, so the depth stays below log2 of the count.
void HashTuple::QuickSort(int l, int r) { // NOLINT(misc-no-recursion)
  int i{l};
  while (i < r) {
    int j{r};
    const int p{(l + r) / 2};
    const std::string pivot{SortedKey(p)};
    do {
      while (Compare(SortedKey(i), pivot) < 0) {
        i++;
      }
      while (Compare(SortedKey(j), pivot) > 0) {
        j--;
      }
      if (i < j) {
        std::swap(sortMap.at(static_cast<std::size_t>(i)), sortMap.at(static_cast<std::size_t>(j)));
        i++;
        j--;
      } else if (i == j) {
        i++;
        j--;
      }
    } while (i <= j);
    // Partition finished, now sort left and right
    // starting with the smaller piece to keep recursion in check
    if (j - l > r - i) {
      // Left part is bigger, look right first
      if (i < r) {
        QuickSort(i, r);
      }
      i = l;
      r = j;
    } else {
      // Right part is bigger, look left first
      if (l < j) {
        QuickSort(l, j);
      }
      l = i;
    }
  }
}

// TXStrHashList.Sort from gdlib's strhash.pas. The sort map survives
// additions and is sorted again from its previous order, which matters for
// tuples that compare equal.
void HashTuple::Sort() {
  if (!hasSortMap) {
    sortMap.resize(keys.size());
    std::iota(sortMap.begin(), sortMap.end(), 0);
    hasSortMap = true;
    sorted = false;
  }
  if (!sorted) {
    const int count{GetCount()};
    for (int n{}; n < count - 1; n++) {
      if (Compare(keys.at(static_cast<std::size_t>(n)), keys.at(static_cast<std::size_t>(n) + 1)) > 0) {
        QuickSort(0, count - 1);
        break;
      }
    }
    sorted = true;
  }
}

// Like TXStrHashList.Add followed by setting the object: a tuple that is
// already stored gets the new mark.
void HashTuple::Add(const Tuple &x, const int n, const int mark) {
  std::string key{Encode(x, n)};
  const auto [iterator, inserted]{indexOfKey.try_emplace(key, GetCount())};
  if (inserted) {
    keys.push_back(std::move(key));
    objects.push_back(mark);
    if (hasSortMap) {
      sortMap.push_back(iterator->second);
      sorted = false;
    }
  } else {
    objects.at(static_cast<std::size_t>(iterator->second)) = mark;
  }
}

// 1-based position of the tuple, 0 if not found
int HashTuple::Find(const Tuple &x, const int n, int &mark) const {
  const auto iterator{indexOfKey.find(Encode(x, n))};
  if (iterator == indexOfKey.end()) {
    return 0;
  }
  mark = objects.at(static_cast<std::size_t>(iterator->second));
  return iterator->second + 1;
}

int HashTuple::GetCount() const {
  return static_cast<int>(keys.size());
}

Tuple HashTuple::Get(const int i, int &n) const {
  return Decode(keys.at(static_cast<std::size_t>(i - 1)), n);
}

Tuple HashTuple::GetSorted(const int i, int &n) {
  Sort();
  return Decode(SortedKey(i - 1), n);
}

int HashTuple::GetText(const int i) const {
  return objects.at(static_cast<std::size_t>(i - 1));
}

int HashTuple::GetSortedText(const int i) {
  Sort();
  return objects.at(static_cast<std::size_t>(sortMap.at(static_cast<std::size_t>(i - 1))));
}

void HashTuple::SetText(const int i, const int t) {
  objects.at(static_cast<std::size_t>(i - 1)) = t;
}

// The object field which holds the explanatory text number is cleared.
void HashTuple::ClearText() {
  objects.assign(objects.size(), 0);
}

void Projection::AddUel(const int dimension, const Tuple &x, const int n, const int mark) {
  tabs[dimension].Add(x, n, mark);
}

void Projection::AddInteger(const int dimension, const int k) {
  Tuple x;
  x[1] = k;
  AddUel(dimension, x, 1, 0);
}

Tuple Projection::GetUel(const int dimension, const int i, int &n) const {
  return tabs[dimension].Get(i, n);
}

Tuple Projection::GetSortedUel(const int dimension, const int i, int &n) {
  return tabs[dimension].GetSorted(i, n);
}

int Projection::GetInteger(const int dimension, const int i) const {
  int n{};
  const Tuple x{GetUel(dimension, i, n)};
  Assert(n == 1, "n == 1");
  return x[1];
}

int Projection::GetCount(const int dimension) const {
  return tabs[dimension].GetCount();
}

int Projection::FindUel(const int dimension, const Tuple &x, const int n, int &mark) const {
  return tabs[dimension].Find(x, n, mark);
}

void Projection::SetText(const int dimension, const int i, const int t) {
  Assert(i >= 1, "i >= 1");
  tabs[dimension].SetText(i, t);
}

int Projection::GetText(const int dimension, const int i) const {
  return tabs[dimension].GetText(i);
}

int Projection::GetSortedText(const int dimension, const int i) {
  return tabs[dimension].GetSortedText(i);
}

// Clear all explanatory text numbers in the projection storage
void Projection::ClearAllText() {
  for (int i{1}; i <= NumDimension; i++) {
    tabs[i].ClearText();
  }
}

void Projection::ClearText(const int dimension) {
  tabs[dimension].ClearText();
}

int main(const int argc, const char *argv[]) {
  const int paramCount{argc - 1};
  const auto paramStr = [&](const int i) {
    return i < argc ? std::string{argv[i]} : std::string{};
  };

  const library::AuditLine auditLine{"GMS2VEDA"};
  if (utils::sameText(paramStr(1), "AUDIT")) {
    std::cout << auditLine.getAuditLine() << '\n';
    return 0;
  }

  GDXSTRINDEXPTRS_INIT(Elements, ElementsPtrs);

  NumErr = 0;

  const std::string help{paramCount == 0 ? "-H" : gdlib::strutilx::UpperCase(paramStr(1))};

  if (help == "--HELP") {
    ShortHelp(auditLine);
    VddHelp();
    return 0;
  }

  if (help == "-H" || help == "-HELP" || help == "/?" || help == "?") {
    ShortHelp(auditLine);
    return 0;
  }

  GdxString msg{};
  if (gdxGetReady(msg.data(), static_cast<int>(msg.size())) == 0) {
    std::cout << "*** Could not load GDX library\n"
              << "*** Msg: " << msg.data() << '\n';
    return 1;
  }

  FnGdx = gdlib::strutilx::CompleteFileExtEx(paramStr(1), ".gdx");
  gdxCreate(&PGX, msg.data(), static_cast<int>(msg.size()));
  gdxOpenRead(PGX, FnGdx.c_str(), &rc);
  if (rc != 0) {
    gdxErrorStr(PGX, rc, msg.data());
    std::cout << "*** Could not open GDX: " << FnGdx << '\n'
              << "*** Msg: " << msg.data() << '\n';
    return 1;
  }

  GetSpecialValues();
  gdxSystemInfo(PGX, &NrSy, &NrUel);
  std::cout << "--- GDX File : Symbols=" << NrSy << " UELs=" << NrUel << '\n';

  if (paramCount == 1) {
    return DumpGdx();
  }

  FnVdd = paramStr(2);

  // Default RunId is the gdx file name. If a runid is given (3rd parameter),
  // it is also used to see what format to write.
  if (paramCount > 2) {
    FnVeda = paramStr(3);
    RunId = StripExt(gdlib::strutilx::ExtractFileNameEx(FnVeda));
    if (utils::sameText(gdlib::strutilx::ExtractFileExtEx(FnVeda), ".csv")) {
      FnVeda = gdlib::strutilx::ChangeFileExtEx(RunId + "_vd", ".csv");
      VedaLine = false;
    } else {
      VedaLine = true;
      FnVeda = gdlib::strutilx::ChangeFileExtEx(FnVeda, ".vd");
    }
  } else {
    RunId = StripExt(gdlib::strutilx::ExtractFileNameEx(FnGdx));
    FnVeda = gdlib::strutilx::ChangeFileExtEx(RunId, ".vd");
    VedaLine = true;
  }

  // Empty strings are different for VEDA and CSV files
  Filler = VedaLine ? "\"-\"" : "";

  LoadVdd(FnVdd);
  if (!paramStr(4).empty()) {
    std::ofstream dumpFile{paramStr(4)};
    if (!dumpFile.is_open()) {
      const int errorNumber{errno};
      ReportError("Could not open dump file: " + paramStr(4));
      ReportError("Msg: " + std::string{std::strerror(errorNumber)});
    } else {
      DumpVdd(dumpFile);
    }
  }

  std::cout << "--- VEDA Cube: Dimensions=" << NumDimension << " Entries=" << NumDataEntry << " Text=" << NumText
            << " SubSets=" << NumSubset << '\n';

  // Match gdx and cube
  Cnt = 0;
  for (int i{1}; i <= NumDataEntry; i++) {
    gdxFindSymbol(PGX, GamsName[i].c_str(), &SyNr);

    if (SyNr <= 0) {
      ReportError("Did not find GAMS name " + GamsName[i] + " in GDX file");
      continue;
    }
    SyName = GetSymbolName(SyNr, SyDim, SyType);
    SyText = GetSymbolText(SyNr, ElemCount, iDummy);

    if (SyDim != GamsDim[i]) {
      ReportError("Symbol dimensions do not match for GAMS name " + GamsName[i]);
      ReportError("GDX dimension=" + std::to_string(SyDim) + " VDD dimension is " + std::to_string(GamsDim[i]));
      continue;
    }

    switch (SyType) {
    case dt_set:
      if (GamsSuff[i] != 0) {
        ReportError("Suffix not allowed for GAMS symbol " + GamsName[i]);
        continue;
      }
      break;
    case dt_par:
      // Apparently Gary wants primal/dual pairs also for parameters
      if (GamsSuff[i] != 0 && GamsSuff[i] != 5) {
        ReportError("Suffix not allowed for GAMS symbol " + GamsName[i]);
        continue;
      }
      break;
    case dt_var:
    case dt_equ:
      if (GamsSuff[i] == 0) {
        ReportError("Suffix missing for GAMS symbol " + GamsName[i]);
        continue;
      }
      break;
    default:
      break;
    }
    Cnt += ElemCount;
  }

  std::cout << "--- VEDA Cube: DataRecords=" << Cnt << '\n';

  for (int i{1}; i <= NumText; i++) {
    gdxFindSymbol(PGX, GamsText[i].c_str(), &SyNr);
    if (SyNr <= 0) {
      ReportError("Did not find GAMS text/set name \"" + GamsText[i] + "\" in GDX file");
      continue;
    }
    SyName = GetSymbolName(SyNr, SyDim, SyType);
    if (SyType != dt_set) {
      ReportError("Gams text \"" + GamsText[i] + "\" not a set");
      continue;
    }

    // We allow multiple dimensions now. Instead let's make sure the dimension
    // of GamsText[i] is the same as the number of indices in the text map.
    const int k{dimensionStore.TextListLength(i)};
    Assert(k >= 1, "k >= 1");
    if (!ExpandMap[i] && SyDim != k) {
      ReportError("Dimension mismatch: Dim(" + GamsText[i] + ")=" + std::to_string(SyDim) + "  Dim in [DimensionText]=" + std::to_string(k));
      continue;
    }
    if (ExpandMap[i] && SyDim != k && !options.RelaxDimensionAll) {
      ReportError("Dimension mismatch: Dim(" + GamsText[i] + ")=" + std::to_string(SyDim) + "  Dim in [DimensionText]=" + std::to_string(k));
      continue;
    }

    // Get the dimension number corresponding to this [DimensionText(All)]
    // entry. Note: SyName is same as GamsText[i].
    int dimensionNumber{-1};
    for (int j{1}; j <= k; j++) {
      const int dimNo{dimensionStore.GetDimensionS(dimensionStore.TextList(i, j))};
      if (dimNo == Parent) {
        continue;
      }
      if (dimensionNumber == -1) {
        dimensionNumber = dimNo;
      }
      if (dimNo != dimensionNumber) {
        ReportError("Record " + SyName + " in [DimensionText(all)] section points to different tabs");
        continue;
      }
      // The Delphi version compares with the last index in every iteration
      for (int nn{1}; nn <= k - 1; nn++) {
        if (dimensionStore.TextList(i, nn) == dimensionStore.TextList(i, k)) {
          ReportError("Duplicate index for " + SyName + " in [DimensionText(all)] section");
          break;
        }
      }
    }
    if (dimensionNumber == -1) {
      ReportError("Record " + SyName + " in [DimensionText(all)] has not a valid tab");
      return 0;
    }
    TextDim[i] = dimensionNumber;
  }

  if (NumErr > 0) {
    return 1;
  }

  // Finally we can dump the VEDA data

  if (options.format == Format::FormatCSV) {
    FnVedaH = gdlib::strutilx::ChangeFileExtEx(RunId + "_vdheader", ".csv");
    if (!OpenFile(f, FnVedaH, FnVeda)) {
      return 1;
    }
  } else if (!OpenFile(f, FnVeda, FnVeda)) {
    return 1;
  }

  if (VedaLine) {
    // VEDA headers
    WriteHeader(f, "GDX2VEDAversion", BuildVersion);
    WriteHeader(f, "ImportID", "Scenario:" + RunId);
    WriteHeader(f, "VEDAFlavor", VEDAFlavor);
    std::string s;
    for (int i{1}; i <= NumDimension; i++) {
      s += dimensionStore.GetTabName(i) + ';';
    }
    s += WritePV(';');
    WriteHeader(f, "Dimensions", ShortString(s));

    if (Parent != -1) {
      s.clear();
      for (int i{1}; i <= NumChildren; i++) {
        if (i > 1) {
          s += "; ";
        }
        s += dimensionStore.GetTabName(Children[i]) + ": " + dimensionStore.GetTabName(Parent);
      }
      WriteHeader(f, "ParentDimensions", ShortString(s));
    }

    bool skip{true};
    s.clear();
    for (int i{1}; i <= NumDimension; i++) {
      if ((!options.SetsAllowedFlag || options.SetsAllowed[i]) && i != AtrPos) {
        if (skip) {
          skip = false;
        } else {
          s += ';';
        }
        s += dimensionStore.GetTabName(i);
      }
    }
    WriteHeader(f, "SetsAllowed", ShortString(s));

    s.clear();
    for (int i{1}; i <= NumDimension; i++) {
      s += dimensionStore.GetTabName(i) + ":63;";
    }
    s += "PV:20";
    if (options.ValueDim == 2) {
      s += ";DV:20";
    }
    WriteHeader(f, "FieldSize", ShortString(s));

    WriteHeader(f, "NotIndexed", WritePV(';'));
    WriteHeader(f, "ValueDim", WritePV(';'));
    WriteHeader(f, "DefaultValueDim", "PV");
    WriteHeader(f, "FieldSeparator", ",");
    WriteHeader(f, "TextDelim", "\"");
    if (options.format == Format::FormatVeda) {
      f << '\n';
    }
  } else {
    // CSV headers
    for (int i{1}; i <= NumDimension; i++) {
      f << '"' << dimensionStore.GetTabName(i) << "\",";
    }
    f << "\"PV\"";
    if (options.ValueDim == 2) {
      f << ",\"DV\"";
    }
    f << '\n';
  }

  if (options.format == Format::FormatCSV) {
    if (!CloseFile(f, FnVedaH)) {
      return 1;
    }
    FnVeda = gdlib::strutilx::ChangeFileExtEx(RunId + "_vd", ".csv");
    if (!OpenFile(f, FnVeda, FnVeda)) {
      return 1;
    }
  }

  // Read all UEL names (strings) in an array
  Uels.assign(static_cast<std::size_t>(NrUel) + 1, std::string{});
  for (int i{1}; i <= NrUel; i++) {
    GdxString uel{};
    int uelMap{};
    gdxUMUelGet(PGX, i, uel.data(), &uelMap);
    Uels.at(static_cast<std::size_t>(i)) = uel.data();
  }

  // Check literals: must be UELs
  CheckLiterals();

  // We will also project all index positions to be able to write a .vde
  // file and attach set text if specified in the [DimensionText] section.
  //
  // EK: For every dimension/tab we need a hash table.
  // Some dimensions/tabs have tuples.
  //
  // Each .vd line is built in this string and written at once. Reusing the
  // string avoids an allocation per line.
  std::string line;
  for (int i{1}; i <= NumDataEntry; i++) {
    gdxFindSymbol(PGX, GamsName[i].c_str(), &SyNr);
    SyName = GetSymbolName(SyNr, SyDim, SyType);
    for (int k{1}; k <= NumDimension; k++) {
      DataLine[k] = Filler;
    }
    const int j{GamsSuff[i] == 0 ? 1 : GamsSuff[i]};

    const bool doSuppressZero{SuppressZero.IndexOf(AtrName[i].c_str()) != -1};

    if (AtrPos > 0) {
      DataLine[AtrPos] = '"' + AtrName[i] + '"';
    }

    LiteralFilter.fill(-1);

    // Prepare for mapping
    dataLineMapping.Clear();
    for (int k{1}; k <= SyDim; k++) {
      const int h{dimensionStore.EntryList(i, k)};
      if (h < 0) {
        LiteralFilter[k] = LiteralUel.at(static_cast<std::size_t>(-h - 1));
      } else {
        dataLineMapping.Insert(dimensionStore.GetDimensionI(h), dimensionStore.GetTupleIndex(h), k);
      }
    }

    gdxDataReadRawStart(PGX, SyNr, &NrRecs);
    while (gdxDataReadRaw(PGX, Indices, Values, &First) != 0) {
      if (!CheckLiteralFilter(Indices, SyDim)) {
        continue;
      }

      if (doSuppressZero) {
        double xx1{}, xx2{};
        switch (j) {
        case 1:
        case 2:
        case 3:
        case 4:
          xx1 = SpecialValueCheck(Values[j - 1]);
          break;
        case 5:
          xx1 = SpecialValueCheck(Values[GMS_VAL_LEVEL]);
          if (options.ValueDim == 2 && (SyType == dt_equ || SyType == dt_var)) {
            xx2 = SpecialValueCheck(Values[GMS_VAL_MARGINAL]);
          }
          break;
        default:
          break;
        }
        if (xx1 == 0.0 && xx2 == 0.0) {
          continue;
        }
      }

      dataLineMapping.WriteDataLines(Indices);

      line.clear();
      WriteVedaLine(line);

      if (options.ValueDim == 2) {
        if (j == 5) {
          WriteValue(line, Values[GMS_VAL_LEVEL]);
        } else {
          WriteValue(line, Values[j - 1]);
        }
        line += ',';
        if (j == 5 && (SyType == dt_equ || SyType == dt_var)) {
          WriteValue(line, Values[GMS_VAL_MARGINAL]);
        } else {
          WriteValue(line, 0.0);
        }
      } else {
        // The suffix lm writes the scale
        WriteValue(line, Values[j - 1]);
      }

      line += '\n';
      f.write(line.data(), static_cast<std::streamsize>(line.size()));
    }
  }
  if (!CloseFile(f, FnVeda)) {
    return 1;
  }

  // Now we write the .vde file (elements/explanatory text file)
  //
  // [DimensionText]: only UELs having explanatory text that are touched by
  //    data are reported
  // [DimensionTextAll]: all UELs having explanatory text are reported
  // [ParentDimensionTextAll]: all UELs in the 2d set(parentuel,uel) with
  //    explanatory text in this set are reported (with extra dimension)
  //
  // The original code looped through the Mark array to write the .vde
  // records. The sort ordering is Dimension,UEL. We keep the same sorting
  // order but the logic becomes more complicated.

  if (!CheckParentDimensionText()) {
    return 1;
  }

  if (VedaLine && options.format == Format::FormatVeda) {
    FnVde = gdlib::strutilx::ChangeFileExtEx(RunId, ".vde");
  } else {
    FnVde = gdlib::strutilx::ChangeFileExtEx(RunId + "_vde", ".csv");
  }

  if (!OpenFile(f, FnVde, FnVde)) {
    return 1;
  }

  // New: write scenario record
  if (!options.ScenarioSet.empty()) {
    WriteScenario(f, options.ScenarioSet);
  }

  // Mark text records
  for (int i{1}; i <= NumText; i++) {
    gdxFindSymbol(PGX, GamsText[i].c_str(), &SyNr);
    if (SyNr <= 0) {
      ReportError("Did not find GAMS text " + GamsText[i] + " in GDX file");
      continue;
    }
    SyName = GetSymbolName(SyNr, SyDim, SyType);

    // Get the dimension number corresponding to this [DimensionText(All)] entry
    const int dimensionNumber{TextDim[i]};

    // SPECIAL CASE. This is [DimensionTextAll] and we just want to add all
    // elements of the set.
    if (ExpandMap[i]) {
      // Create mapping so we can drop the parent dimension introduced by GDXMERGE
      for (int j{1}; j <= SyDim; j++) {
        IndexMapping[j] = -1;
      }
      int k{1};
      const int textDimension{std::min(SyDim, dimensionStore.TextListLength(i))};
      for (int j{1}; j <= textDimension; j++) {
        const int dimNo{dimensionStore.GetDimensionS(dimensionStore.TextList(i, j))};
        if (dimNo != Parent) {
          IndexMapping[j] = k;
          k++;
        }
      }
      SyDimMapped = k - 1;

      gdxDataReadRawStart(PGX, SyNr, &NrRecs);
      while (gdxDataReadRaw(PGX, Indices, Values, &First) != 0) {
        // Extract explanatory text number
        int nn{Round(Values[GMS_VAL_LEVEL])};

        // Mapping: delete parent dimension
        for (int j{1}; j <= textDimension; j++) {
          if (IndexMapping[j] > 0) {
            MappedIndices[IndexMapping[j]] = Indices[j - 1];
          }
        }

        // Add to projection data structure
        if (nn == 0) {
          nn = -1;
        }
        projection.AddUel(dimensionNumber, MappedIndices, SyDimMapped, nn);
      }
      continue;
    }

    // Create mapping
    for (int j{1}; j <= SyDim; j++) {
      IndexMapping[j] = -1;
    }
    for (int j{1}; j <= SyDim; j++) {
      const int k{dimensionStore.GetHash(dimensionStore.TextList(i, j))};
      Assert(IndexMapping[j] == -1, "IndexMapping[j] == -1");
      IndexMapping[j] = dimensionStore.GetTupleIndex(k);
      Assert(IndexMapping[j] > 0, "IndexMapping[j] > 0");
    }

    const int uelLength{dimensionStore.GetNumTuple(dimensionNumber)};

    gdxDataReadRawStart(PGX, SyNr, &NrRecs);
    while (gdxDataReadRaw(PGX, Indices, Values, &First) != 0) {
      // See if the tuple Indices[1]...Indices[n] is stored. We may need to
      // map "x" to "-.-.x" or "x.y" to "x.-.y.-".
      MappedIndices.fill(0);
      for (int j{1}; j <= SyDim; j++) {
        MappedIndices[IndexMapping[j]] = Indices[j - 1];
      }

      // Extract explanatory text number
      int nn{Round(Values[GMS_VAL_LEVEL])};
      if (nn == 0) {
        nn = -1;
      }

      // Find UEL in hash table and store this number alongside the UEL tuple
      int mark{};
      const int j{projection.FindUel(dimensionNumber, MappedIndices, uelLength, mark)};
      if (j > 0) {
        projection.SetText(dimensionNumber, j, nn);
      }
    }
  }

  // Run over child dimensions. Parents and children are one dimensional.
  for (int i{1}; i <= NumParentDimensionTextSets; i++) {
    const int dimensionNumber{ParentDimensionText[i].Child};
    Assert(dimensionStore.GetNumTuple(dimensionNumber) == 1, "dimensionStore.GetNumTuple(dimensionNumber) == 1");

    // Find the 2d GAMS set
    gdxFindSymbol(PGX, ParentDimensionText[i].GamsSetName.c_str(), &SyNr);

    // Loop through the set
    int childIndex{2}, parentIndex{1};
    if (ParentDimensionText[i].Child == ParentDimensionText[i].Index1) {
      childIndex = 1;
      parentIndex = 2;
    }
    gdxDataReadRawStart(PGX, SyNr, &ElemCount);
    while (gdxDataReadRaw(PGX, Indices, Values, &First) != 0) {
      const int parentUel{Indices[parentIndex - 1]};
      const int childUel{Indices[childIndex - 1]};
      int explanText{Round(Values[GMS_VAL_LEVEL])};
      if (explanText == 0) {
        explanText = -1;
      }
      MappedIndices[1] = childUel;
      MappedIndices[2] = -parentUel;
      projection.AddUel(dimensionNumber, MappedIndices, 2, explanText);
    }
  }

  CntTxt = 0;
  for (int i{1}; i <= NumDimension; i++) {
    const std::string dimensionName{dimensionStore.GetTabName(i)};

    const int count{projection.GetCount(i)};
    for (int j{1}; j <= count; j++) {
      int n{};
      Tuple x{projection.GetSortedUel(i, j, n)};
      const int mark{projection.GetSortedText(i, j)};
      if (mark == 0) {
        continue;
      }
      if (n == 2 && x[2] < 0) {
        // We have a parent field
        ParentField = ShortString('"' + Uels.at(static_cast<std::size_t>(-x[2])) + '"');
        n = 1;
      } else {
        ParentField = Filler;
      }

      const std::string s{FormIndices(x, n)};

      std::string tmp;
      if (mark == -1) {
        tmp = s;
      } else {
        tmp = ShortString('"' + GetElemText(mark, NodeNr) + '"');
      }
      if (Parent == -1) {
        f << '"' << dimensionName << "\"," << s << ',' << tmp << '\n';
      } else {
        f << '"' << dimensionName << "\"," << ParentField << ',' << s << ',' << tmp << '\n';
      }
      CntTxt++;
    }
  }

  // Now we write the .vds file

  if (VedaLine && options.format == Format::FormatVeda) {
    FnVds = gdlib::strutilx::ChangeFileExtEx(RunId, ".vds");
  } else {
    FnVds = gdlib::strutilx::ChangeFileExtEx(RunId + "_vds", ".csv");
  }

  if (!OpenFile(g, FnVds, FnVds)) {
    return 1;
  }

  // EK: the purpose of the subsets is not very clear to me due to lack of
  // documentation and brevity of the answered emails. This is therefore
  // largely by guessing.

  CntSub = 0;

  for (int i{1}; i <= NumDimension; i++) {
    // Any subsets for this dimension?
    if (DimSubset[i] == 0) {
      continue;
    }

    DataLine[1] = ShortString('"' + dimensionStore.GetTabName(i) + '"');

    projection.ClearAllText();

    // Run through list of subsets
    int n{DimSubset[i]};
    while (n > 0) {
      DataLine[2] = ShortString('"' + Subset[n] + '"');

      projection.ClearText(i);

      // Do all sets belonging to one subset
      int k{n};
      while (k > 0) {
        gdxFindSymbol(PGX, GamsSubset[k].c_str(), &SyNr);
        if (SyNr <= 0) {
          ReportError("Did not find GAMS symbol " + GamsSubset[k] + " in GDX file");
          k = NextSubset[k];
          continue;
        }
        SyName = GetSymbolName(SyNr, SyDim, SyType);
        if (SyType != dt_set && SyType != dt_par) {
          ReportError("Not set or parameter data type for GAMS symbol " + GamsSubset[k]);
          k = NextSubset[k];
          continue;
        }

        // Make sure the dimension of the GAMS set is <= the dimension of the tab.
        // The Delphi version ends the program here with exit code 0.
        switch (ParentOfSubset[k]) {
        case SubsetType::NoParent:
          if (SyDim > dimensionStore.GetNumTuple(i)) {
            ReportError("Dimension too large " + GamsSubset[k]);
            return 0;
          }
          break;
        case SubsetType::ParentIsIndex1:
        case SubsetType::ParentIsIndex2:
          if (SyDim != 2) {
            ReportError("Dimension of parent subset " + GamsSubset[k] + " must be 2");
            return 0;
          }
          break;
        }

        // Make sure the number of different indices in the subset record is
        // equal to the dimension of the GAMS symbol
        if (ParentOfSubset[k] == SubsetType::NoParent) {
          for (int j{1}; j <= dimensionStore.GetSubsetTuples(k); j++) {
            const int nn{dimensionStore.GetSubset(k, j)};
            for (int jj{1}; jj <= j - 1; jj++) {
              if (nn == dimensionStore.GetSubset(k, jj)) {
                ReportError("Duplicate tuple member in " + GamsSubset[k]);
                return 0;
              }
            }
          }
          if (SyDim != dimensionStore.GetSubsetTuples(k)) {
            ReportError("Dimension does not match " + GamsSubset[k]);
            return 0;
          }

          // Set up index mapping for GAMS index -> tuple member index
          IndexMapping.fill(-1);
          L = dimensionStore.GetNumTuple(i);
          for (int j{1}; j <= SyDim; j++) {
            const int nn{dimensionStore.GetSubset(k, j)};
            for (int jj{1}; jj <= L; jj++) {
              if (nn == dimensionStore.GetTupleI(i, jj)) {
                IndexMapping[j] = jj;
                break;
              }
            }
            if (IndexMapping[j] == -1) {
              ReportError("Index error in " + GamsSubset[k]);
              return 0;
            }
          }
        }

        gdxDataReadRawStart(PGX, SyNr, &NrRecs);
        while (gdxDataReadRaw(PGX, Indices, Values, &First) != 0) {
          switch (ParentOfSubset[k]) {
          case SubsetType::NoParent: {
            for (int j{1}; j <= L; j++) {
              MappedIndices[j] = 0;
            }
            for (int j{1}; j <= SyDim; j++) {
              MappedIndices[IndexMapping[j]] = Indices[j - 1];
            }

            int mark{};
            const int nn{projection.FindUel(i, MappedIndices, L, mark)};
            if (nn > 0) {
              // Set mark
              projection.SetText(i, nn, 1);
            }
            break;
          }
          case SubsetType::ParentIsIndex1:
            MappedIndices[1] = Indices[1];
            MappedIndices[2] = Indices[0];
            MappedIndices[3] = -1;
            projection.AddUel(i, MappedIndices, 3, 1);
            break;
          case SubsetType::ParentIsIndex2:
            MappedIndices[1] = Indices[0];
            MappedIndices[2] = Indices[1];
            MappedIndices[3] = -1;
            projection.AddUel(i, MappedIndices, 3, 1);
            break;
          }
        }

        k = NextSubset[k];
      }

      // Now we dump the subset
      for (int nn{1}; nn <= projection.GetCount(i); nn++) {
        if (projection.GetSortedText(i, nn) != 1) {
          continue;
        }

        const Tuple x{projection.GetSortedUel(i, nn, L)};

        std::string s;
        if (L == 3 && x[3] == -1) {
          s = ShortString('"' + Uels.at(static_cast<std::size_t>(x[1])) + '"');
          ParentField = ShortString('"' + Uels.at(static_cast<std::size_t>(x[2])) + '"');
        } else {
          s = '"';
          for (int j{1}; j <= L; j++) {
            if (j > 1) {
              s += options.TupleSeparator;
            }
            const int uel{x[j]};
            if (uel != 0) {
              s += Uels.at(static_cast<std::size_t>(uel));
            }
          }
          s += '"';
          s = ShortString(s);
          ParentField = Filler;
        }

        if (Parent == -1) {
          g << DataLine[1] << ',' << DataLine[2] << ',' << s << '\n';
        } else {
          g << DataLine[1] << ',' << ParentField << ',' << DataLine[2] << ',' << s << '\n';
        }
        CntSub++;
      }

      const std::string &subsetName{Subset[n]};
      n = NextSet[n];

      // Write xxxSET record to .vde file. It is written if a GDX symbol has
      // the name of the subset. The Delphi version meant to check that this
      // symbol is a set, but `not SyType = integer(dt_set)` is never true.
      int symbolNumber{};
      if (gdxFindSymbol(PGX, subsetName.c_str(), &symbolNumber) == 0 || symbolNumber <= 0) {
        continue;
      }

      GdxString symbolName{};
      int symbolDimension{}, symbolType{};
      if (gdxSymbolInfo(PGX, symbolNumber, symbolName.data(), &symbolDimension, &symbolType) == 0) {
        continue;
      }
      GdxString symbolText{};
      int recordCount{}, userInfo{};
      if (gdxSymbolInfoX(PGX, symbolNumber, &recordCount, &userInfo, symbolText.data()) == 0) {
        continue;
      }

      // If there is no explanatory text, use the name of the set
      std::string tmp{symbolText.data()};
      if (tmp.empty()) {
        tmp = DataLine[2];
      } else if (tmp.find('"') == std::string::npos) {
        tmp = Quoted(tmp, '"');
      } else {
        tmp = Quoted(tmp, '\'');
      }

      ParentField = Filler;

      const std::string s{ShortString('"' + dimensionStore.GetTabName(i) + "SET\"")};
      if (Parent == -1) {
        f << s << ',' << DataLine[2] << ',' << tmp << '\n';
      } else {
        f << s << ',' << ParentField << ',' << DataLine[2] << ',' << tmp << '\n';
      }
      CntTxt++;
    }
  }

  if (!CloseFile(f, FnVde)) {
    return 1;
  }
  std::cout << "--- VEDA Cube: TextRecords=" << CntTxt << '\n';

  if (!CloseFile(g, FnVds)) {
    return 1;
  }
  std::cout << "--- VEDA Cube: SubSRecords=" << CntSub << '\n';

  return 0;
}

} // namespace gdx2veda

int main(const int argc, const char *argv[]) {
  // The Delphi version aborts on a failed assertion, and reads or writes
  // outside of an array on some faulty .vdd files. The port stops with an
  // internal error and exit code 1 instead. The messages don't use what() of
  // the standard library exceptions, which differs between platforms.
  try {
    return gdx2veda::main(argc, argv);
  } catch (const gdx2veda::AssertionFailure &exception) {
    std::cout << "*** Internal error: Assertion failure (" << exception.what() << ")\n";
  } catch (const std::out_of_range &) {
    std::cout << "*** Internal error: Index out of range\n";
  } catch (const std::bad_alloc &) {
    std::cout << "*** Internal error: Out of memory\n";
  } catch (const std::exception &) {
    std::cout << "*** Internal error\n";
  }
  return 1;
}
