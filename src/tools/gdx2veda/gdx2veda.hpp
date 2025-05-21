#ifndef GDX_GDX2VEDA_H
#define GDX_GDX2VEDA_H

#include <fstream>
#include <string>
#include <vector>

#include "../library/common.hpp"
#include "../library/short_string.hpp"
#include "container.hpp"
#include "vdd.hpp"

// Global constants
#include "../../../generated/gclgms.h"
// GDX library interface
#include "../../../generated/gdxcc.h"

namespace gdx2veda {

struct MyHashList {
  int Compare(const library::ShortString &PS1, const library::ShortString &PS2);
};

class HashTuple {
  MyHashList StringStore;
  library::ShortString Encode(const gdxUelIndex_t &x, int n);
  void Decode(const library::ShortString &s, const gdxUelIndex_t &x, int n);

public:
  HashTuple();
  void Add(const gdxUelIndex_t &x, int n, int mark);
  int Find(const gdxUelIndex_t &x, int n, int &mark);
  int GetCount();
  const gdxUelIndex_t &Get(int i, int &n);
  const gdxUelIndex_t &GetSorted(int i, int &n);
  void SetText(int i, int t);
  int GetText(int i);
  int GetSortedText(int i);
  void ClearText();
};

class Projection {
  library::Container<HashTuple> tabs{GMS_MAX_INDEX_DIM};

public:
  Projection();
  int AddUel(int dimension, const gdxUelIndex_t &x, int n, int &mark);
  int AddInteger(int dimension, int k);
  const gdxUelIndex_t &GetUel(int dimension, int i, int &n);
  const gdxUelIndex_t &GetSortedUel(int dimension, int i, int &n);
  int GetInteger(int dimension, int i);
  int GetCount(int dimension);
  int FindUel(int dimension, const gdxUelIndex_t &x, int n, int &mark);
  void SetText(int dimension, int i, int t);
  int GetText(int dimension, int i);
  int GetSortedText(int dimension, int i);
  void ClearText(int dimension);
  void ClearAllText();
};

class DataLineMapping {
  library::Container<std::vector<int>> v{GMS_MAX_INDEX_DIM};

public:
  DataLineMapping();
  void Clear();
  void Insert(int Dimension, int TupleIndex, int EntryIndex);
  void WriteDataLines(const gdxUelIndex_t &Indices, library::Container<library::ShortString> &Uels);
};

std::string StripExt(const std::string &fln); // 623

std::string DQuotedStr(const std::string &s); // 647

void WriteHeader(std::ofstream &f, const std::string &key, const std::string &value); // 660

void ShortHelp(const library::AuditLine &auditLine); // 959

void WriteDataLine(); // 1089

void GetSpecialValues(const gdxHandle_t &PGX); // 1125

bool IsASpecialValue(double v, library::ShortString &MappedValue, bool &IsAString); // 1143

void WriteValue(std::ofstream &f, double v); // 1164

std::string WritePV(char sepchar); // 1179

std::string FormIndices(const gdxUelIndex_t &x, int n); // 1271

void CheckLiterals(); // 1302

bool CheckLiteralFilter(const gdxUelIndex_t &Indices, int N); // 1316

double SpecialValueCheck(double d); // 1388

int main(int argc, const char *argv[]);

} // namespace gdx2veda

#endif // GDX_GDX2VEDA_H
