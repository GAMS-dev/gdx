/*
* GAMS - General Algebraic Modeling System GDX API
*
* Copyright (c) 2017-2024 GAMS Software GmbH <support@gams.com>
* Copyright (c) 2017-2024 GAMS Development Corp. <support@gams.com>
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

#include "doctest.hpp"
#include "gdx.hpp"
#include <array>
#include <charconv>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace GDX_NS gdx::tests::docexampletests {

TEST_SUITE_BEGIN( "Documentation examples tests" );

static void ReportGDXError(TGXFileObj &gdx) {
   std::array<char, GMS_SSSIZE> S {};
   std::cout << "**** Fatal GDX Error" << std::endl;
   gdx.gdxErrorStr(gdx.gdxGetLastError(), S.data());
   std::cout << "**** " << S.data() << std::endl;
   exit(1);
}

constexpr static auto tmpGdxFilename {"db.gdx"}, producer {"docexampletests"};

TEST_CASE("Test writing data using strings")
{
   TGXFileObj gdx;

   int ErrNr {};
   REQUIRE(gdx.gdxOpenWrite( tmpGdxFilename, producer, ErrNr ));

   if(!gdx.gdxDataWriteStrStart("Demand","Demand data",1,dt_par,0))
      ReportGDXError(gdx);

   gdxStrIndexPtrs_t IndxS {};
   gdxStrIndex_t Indx {};
   GDXSTRINDEXPTRS_INIT( Indx, IndxS );
   gdxValues_t Values {};
   strcpy(IndxS[0], "New-York");
   Values[0] = 324.0;
   REQUIRE(gdx.gdxDataWriteStr((const char **)IndxS,Values));

   strcpy(IndxS[0], "Chicago");
   Values[0] = 299.0;
   REQUIRE(gdx.gdxDataWriteStr((const char **)IndxS,Values));

   if(!gdx.gdxDataWriteDone())
      ReportGDXError(gdx);

   REQUIRE_FALSE( gdx.gdxClose() );

   std::filesystem::remove(tmpGdxFilename);
}

// Reads back the parameter "Demand" written by the writing examples and checks its records
static void CheckDemandFile()
{
   TGXFileObj gdx;
   int ErrNr {};
   REQUIRE(gdx.gdxOpenRead( tmpGdxFilename, ErrNr ));
   int SyNr, NrRecs, DimFrst;
   REQUIRE(gdx.gdxFindSymbol("Demand", SyNr));
   REQUIRE(gdx.gdxDataReadStrStart(SyNr, NrRecs));
   REQUIRE_EQ(2, NrRecs);
   gdxStrIndexPtrs_t IndxS {};
   gdxStrIndex_t Indx {};
   GDXSTRINDEXPTRS_INIT( Indx, IndxS );
   gdxValues_t Values {};
   REQUIRE(gdx.gdxDataReadStr(IndxS, Values, DimFrst));
   REQUIRE_EQ(std::string {"New-York"}, IndxS[0]);
   REQUIRE_EQ(324.0, Values[0]);
   REQUIRE(gdx.gdxDataReadStr(IndxS, Values, DimFrst));
   REQUIRE_EQ(std::string {"Chicago"}, IndxS[0]);
   REQUIRE_EQ(299.0, Values[0]);
   REQUIRE(gdx.gdxDataReadDone());
   REQUIRE_FALSE( gdx.gdxClose() );
}

TEST_CASE("Test writing data using integers (raw)")
{
   TGXFileObj gdx;

   int ErrNr {};
   REQUIRE(gdx.gdxOpenWrite( tmpGdxFilename, producer, ErrNr ));

   if(!gdx.gdxUELRegisterRawStart())
      ReportGDXError(gdx);
   REQUIRE(gdx.gdxUELRegisterRaw("New-York"));
   REQUIRE(gdx.gdxUELRegisterRaw("Chicago"));
   if(!gdx.gdxUELRegisterDone())
      ReportGDXError(gdx);

   if(!gdx.gdxDataWriteRawStart("Demand","Demand data",1,dt_par,0))
      ReportGDXError(gdx);

   gdxUelIndex_t IndxI {};
   gdxValues_t Values {};
   IndxI[0] = 1;
   Values[0] = 324.0;
   REQUIRE(gdx.gdxDataWriteRaw(IndxI,Values));

   IndxI[0] = 2;
   Values[0] = 299.0;
   REQUIRE(gdx.gdxDataWriteRaw(IndxI,Values));

   if(!gdx.gdxDataWriteDone())
      ReportGDXError(gdx);

   REQUIRE_FALSE( gdx.gdxClose() );

   CheckDemandFile();

   std::filesystem::remove(tmpGdxFilename);
}

TEST_CASE("Test writing data using integers (mapped)")
{
   TGXFileObj gdx;

   int ErrNr {};
   REQUIRE(gdx.gdxOpenWrite( tmpGdxFilename, producer, ErrNr ));

   if(!gdx.gdxUELRegisterMapStart())
      ReportGDXError(gdx);
   REQUIRE(gdx.gdxUELRegisterMap(1000,"New-York"));
   REQUIRE(gdx.gdxUELRegisterMap(2000,"Chicago"));
   if(!gdx.gdxUELRegisterDone())
      ReportGDXError(gdx);

   if(!gdx.gdxDataWriteMapStart("Demand","Demand data",1,dt_par,0))
      ReportGDXError(gdx);

   gdxUelIndex_t IndxI {};
   gdxValues_t Values {};
   IndxI[0] = 1000;
   Values[0] = 324.0;
   REQUIRE(gdx.gdxDataWriteMap(IndxI,Values));

   IndxI[0] = 2000;
   Values[0] = 299.0;
   REQUIRE(gdx.gdxDataWriteMap(IndxI,Values));

   if(!gdx.gdxDataWriteDone())
      ReportGDXError(gdx);

   REQUIRE_FALSE( gdx.gdxClose() );

   CheckDemandFile();

   std::filesystem::remove(tmpGdxFilename);
}

// Writes a record with string keys; used to set up input files for the reading examples
static void WriteStrRecord(TGXFileObj &gdx, const std::vector<std::string> &keys, double level)
{
   gdxStrIndexPtrs_t IndxS {};
   gdxStrIndex_t Indx {};
   GDXSTRINDEXPTRS_INIT( Indx, IndxS );
   gdxValues_t Values {};
   for(size_t i{}; i<keys.size(); i++)
      strcpy(IndxS[i], keys[i].c_str());
   Values[0] = level;
   REQUIRE(gdx.gdxDataWriteStr((const char **)IndxS,Values));
}

// Writes the one dimensional parameter "x" that the reading examples expect
static void WriteXFile()
{
   TGXFileObj gdx;
   int ErrNr {};
   REQUIRE(gdx.gdxOpenWrite( tmpGdxFilename, producer, ErrNr ));
   REQUIRE(gdx.gdxDataWriteStrStart("x","",1,dt_par,0));
   WriteStrRecord(gdx, {"New-York"}, 324.0);
   WriteStrRecord(gdx, {"Chicago"}, 299.0);
   WriteStrRecord(gdx, {"Topeka"}, 274.0);
   REQUIRE(gdx.gdxDataWriteDone());
   REQUIRE_FALSE( gdx.gdxClose() );
}

TEST_CASE("Test reading data using strings")
{
   WriteXFile();

   TGXFileObj gdx;
   int ErrNr {};
   REQUIRE(gdx.gdxOpenRead( tmpGdxFilename, ErrNr ));

   // From here on, this follows the example in the README
   int SyNr;
   REQUIRE(gdx.gdxFindSymbol("x",SyNr));

   std::array<char, GMS_SSSIZE> SyName {};
   int SyDim, SyTyp;
   REQUIRE(gdx.gdxSymbolInfo(SyNr,SyName.data(),SyDim,SyTyp));
   REQUIRE_EQ(1, SyDim);
   REQUIRE_EQ(dt_par, SyTyp);

   int NrRecs;
   REQUIRE(gdx.gdxDataReadStrStart(SyNr,NrRecs));
   REQUIRE_EQ(3, NrRecs);

   gdxStrIndexPtrs_t IndxS {};
   gdxStrIndex_t Indx {};
   GDXSTRINDEXPTRS_INIT( Indx, IndxS );
   gdxValues_t Values {};
   int DimFrst;
   const std::array<std::string, 3> expectedUels {"New-York", "Chicago", "Topeka"};
   const std::array expectedLevels {324.0, 299.0, 274.0};
   int N {};
   while(gdx.gdxDataReadStr(IndxS,Values,DimFrst)) {
      REQUIRE_LT(N, 3);
      REQUIRE_EQ(expectedUels[N], IndxS[0]);
      REQUIRE_EQ(expectedLevels[N], Values[0]);
      N++;
   }
   REQUIRE_EQ(3, N);

   REQUIRE(gdx.gdxDataReadDone());
   REQUIRE_FALSE( gdx.gdxClose() );

   std::filesystem::remove(tmpGdxFilename);
}

TEST_CASE("Test reading data using integers (raw)")
{
   WriteXFile();

   TGXFileObj gdx;
   int ErrNr {};
   REQUIRE(gdx.gdxOpenRead( tmpGdxFilename, ErrNr ));

   // From here on, this follows the example in the README
   int SyNr;
   REQUIRE(gdx.gdxFindSymbol("x",SyNr));

   std::array<char, GMS_SSSIZE> SyName {};
   int SyDim, SyTyp;
   REQUIRE(gdx.gdxSymbolInfo(SyNr,SyName.data(),SyDim,SyTyp));
   REQUIRE_EQ(1, SyDim);
   REQUIRE_EQ(dt_par, SyTyp);

   int NrRecs;
   REQUIRE(gdx.gdxDataReadRawStart(SyNr,NrRecs));
   REQUIRE_EQ(3, NrRecs);

   gdxUelIndex_t IndxI {};
   gdxValues_t Values {};
   int DimFrst, UsrMap;
   std::array<char, GMS_SSSIZE> S {};
   // Raw UEL numbers are assigned in the order the strings were registered when writing the file
   const std::array<std::string, 3> expectedUels {"New-York", "Chicago", "Topeka"};
   const std::array expectedLevels {324.0, 299.0, 274.0};
   int N {};
   while(gdx.gdxDataReadRaw(IndxI,Values,DimFrst)) {
      REQUIRE_LT(N, 3);
      REQUIRE_EQ(N+1, IndxI[0]);
      REQUIRE_EQ(expectedLevels[N], Values[0]);
      REQUIRE(gdx.gdxUMUelGet(IndxI[0],S.data(),UsrMap));
      REQUIRE_EQ(expectedUels[N], S.data());
      REQUIRE_EQ(-1, UsrMap);// no user mapping registered
      N++;
   }
   REQUIRE_EQ(3, N);

   REQUIRE(gdx.gdxDataReadDone());
   REQUIRE_FALSE( gdx.gdxClose() );

   std::filesystem::remove(tmpGdxFilename);
}

TEST_CASE("Test reading data using integers (mapped)")
{
   WriteXFile();

   TGXFileObj gdx;
   int ErrNr {};
   REQUIRE(gdx.gdxOpenRead( tmpGdxFilename, ErrNr ));

   // From here on, this follows the example in the README
   REQUIRE(gdx.gdxUELRegisterMapStart());
   REQUIRE(gdx.gdxUELRegisterMap(1000,"New-York"));
   REQUIRE(gdx.gdxUELRegisterMap(2000,"Chicago"));
   REQUIRE(gdx.gdxUELRegisterDone());

   int SyNr;
   REQUIRE(gdx.gdxFindSymbol("x",SyNr));

   std::array<char, GMS_SSSIZE> SyName {};
   int SyDim, SyTyp;
   REQUIRE(gdx.gdxSymbolInfo(SyNr,SyName.data(),SyDim,SyTyp));
   REQUIRE_EQ(1, SyDim);
   REQUIRE_EQ(dt_par, SyTyp);

   // NrRecs is the maximum number of records, it includes the one for the unregistered "Topeka"
   int NrRecs;
   REQUIRE(gdx.gdxDataReadMapStart(SyNr,NrRecs));
   REQUIRE_EQ(3, NrRecs);

   gdxUelIndex_t IndxI {};
   gdxValues_t Values {};
   int DimFrst;
   std::array<char, GMS_SSSIZE> S {};
   const std::array expectedKeys {1000, 2000};
   const std::array<std::string, 2> expectedUels {"New-York", "Chicago"};
   const std::array expectedLevels {324.0, 299.0};
   int NrRead {};
   for(int N{1}; N<=NrRecs; N++) {
      if(gdx.gdxDataReadMap(N,IndxI,Values,DimFrst)) {
         REQUIRE_LT(NrRead, 2);
         REQUIRE_EQ(expectedKeys[NrRead], IndxI[0]);
         REQUIRE_EQ(expectedLevels[NrRead], Values[0]);
         REQUIRE(gdx.gdxGetUEL(IndxI[0],S.data()));
         REQUIRE_EQ(expectedUels[NrRead], S.data());
         NrRead++;
      }
   }
   REQUIRE_EQ(2, NrRead);

   REQUIRE(gdx.gdxDataReadDone());

   // The record for "Topeka" was skipped
   NrRecs = gdx.gdxDataErrorCount();
   REQUIRE_EQ(1, NrRecs);

   REQUIRE_FALSE( gdx.gdxClose() );

   std::filesystem::remove(tmpGdxFilename);
}

TEST_CASE("Test reading data using a filter")
{
   // Input file with set I and parameter A(I,*) from the GAMS fragment in the README
   {
      TGXFileObj gdx;
      int ErrNr {};
      REQUIRE(gdx.gdxOpenWrite( tmpGdxFilename, producer, ErrNr ));
      REQUIRE(gdx.gdxDataWriteStrStart("I","",1,dt_set,0));
      for(const char *uel : {"New-York", "Chicago", "Topeka", "Stockholm"})
         WriteStrRecord(gdx, {uel}, 0.0);
      REQUIRE(gdx.gdxDataWriteDone());
      REQUIRE(gdx.gdxDataWriteStrStart("A","",2,dt_par,0));
      WriteStrRecord(gdx, {"New-York", "jan"}, 1.0);
      WriteStrRecord(gdx, {"Chicago", "feb"}, 2.0);
      WriteStrRecord(gdx, {"Topeka", "mar"}, 3.0);  // filtered out
      WriteStrRecord(gdx, {"Stockholm", "jan"}, 4.0);// filtered out
      REQUIRE(gdx.gdxDataWriteDone());
      REQUIRE_FALSE( gdx.gdxClose() );
   }

   TGXFileObj gdx;
   int ErrNr {};
   REQUIRE(gdx.gdxOpenRead( tmpGdxFilename, ErrNr ));

   // From here on, this follows the example in the README
   REQUIRE(gdx.gdxUELRegisterMapStart());
   REQUIRE(gdx.gdxUELRegisterMap( 1000, "New-York" ));
   REQUIRE(gdx.gdxUELRegisterMap( 2000, "Chicago" ));
   REQUIRE(gdx.gdxUELRegisterDone());
   REQUIRE(gdx.gdxFilterRegisterStart(123));
   REQUIRE(gdx.gdxFilterRegister(1000));
   REQUIRE(gdx.gdxFilterRegister(2000));
   REQUIRE(gdx.gdxFilterRegisterDone());

   std::array filterAction {
      123, //filter for I
      gdx::DOMC_EXPAND // expand (=-1)
   };

   int NrUnMapped, LastMapped;
   REQUIRE(gdx.gdxUMUelInfo(NrUnMapped, LastMapped));
   REQUIRE_EQ(2000, LastMapped);

   int SyNr;
   REQUIRE(gdx.gdxFindSymbol("A", SyNr));

   std::array<char, GMS_SSSIZE> SyName {};
   int SyDim, SyTyp;
   REQUIRE(gdx.gdxSymbolInfo(SyNr, SyName.data(), SyDim, SyTyp));
   REQUIRE_EQ(2, SyDim);
   REQUIRE_EQ(dt_par, SyTyp);

   // Only the records for New-York and Chicago pass the filter
   int NrRecs;
   REQUIRE(gdx.gdxDataReadFilteredStart(SyNr, filterAction.data(), NrRecs));
   REQUIRE_EQ(2, NrRecs);

   gdxUelIndex_t IndxI {};
   gdxValues_t Values {};
   int DimFrst;
   const std::array<std::array<int, 2>, 2> expectedKeys {{ {1000, 2001}, {2000, 2002} }};
   const std::array expectedLevels {1.0, 2.0};
   for(int N{1}; N<=NrRecs; N++) {
      REQUIRE(gdx.gdxDataReadMap(N, IndxI, Values, DimFrst));
      REQUIRE_EQ(expectedKeys[N-1][0], IndxI[0]);
      REQUIRE_EQ(expectedKeys[N-1][1], IndxI[1]);
      REQUIRE_EQ(expectedLevels[N-1], Values[0]);
   }
   // The records for Topeka and Stockholm are flagged as error records and skipped
   REQUIRE_EQ(2, gdx.gdxDataErrorCount());

   REQUIRE(gdx.gdxDataReadDone());

   // "jan" and "feb" were mapped automatically by the expand action, "mar" only occurs in a skipped record
   int NewLastMapped;
   REQUIRE(gdx.gdxUMUelInfo(NrUnMapped, NewLastMapped));
   REQUIRE_EQ(2002, NewLastMapped);
   const std::array<std::string, 2> expectedNewUels {"jan", "feb"};
   for(int N{LastMapped + 1}; N<=NewLastMapped; N++) {
      std::array<char, GMS_SSSIZE> S {};
      REQUIRE(gdx.gdxGetUEL(N,S.data()));
      REQUIRE_EQ(expectedNewUels[N-LastMapped-1], S.data());
   }

   REQUIRE_FALSE( gdx.gdxClose() );

   std::filesystem::remove(tmpGdxFilename);
}

TEST_CASE("Test dealing with acronyms")
{
   // This follows the example in the README with checks instead of output
   {
      int ErrNr;
      TGXFileObj gdx;
      REQUIRE(gdx.gdxOpenWriteEx( tmpGdxFilename, producer, 0, ErrNr ));

      // register the unique elements i1..i5
      REQUIRE(gdx.gdxUELRegisterRawStart());
      for(int N{1}; N<=5; N++)
      {
         std::array<char, 32> buf {"i"};
         auto [ptr, ec] = std::to_chars(buf.data()+1, buf.data()+buf.size()-1, N);
         *ptr = '\0';
         REQUIRE(gdx.gdxUELRegisterRaw( buf.data() ));
      }
      REQUIRE(gdx.gdxUELRegisterDone());

      // write a parameter with two acronyms (acronym indices 2 and 4 for i2 and i4)
      gdxUelIndex_t uels {};
      gdxValues_t values {};
      REQUIRE(gdx.gdxDataWriteRawStart( "symb1", "text for symb1", 1, dt_par, 0 ));
      for(int N{1}; N<=5; N++) {
         uels[0] = N;
         values[GMS_VAL_LEVEL] = (N == 2 || N == 4) ? gdx.gdxAcronymValue( N ) : N;
         REQUIRE(gdx.gdxDataWriteRaw( uels, values ));
      }
      REQUIRE(gdx.gdxDataWriteDone());

      // provide the names for the acronyms used
      REQUIRE_EQ(2, gdx.gdxAcronymCount());
      int acrindx;
      std::array<char, GMS_SSSIZE> acrtext {}, acrname {};
      for(int N{1}; N<=gdx.gdxAcronymCount(); N++) {
         REQUIRE(gdx.gdxAcronymGetInfo( N, acrname.data(), acrtext.data(), acrindx ));
         REQUIRE_EQ(2*N, acrindx);
         if(acrindx == 2)
            REQUIRE(gdx.gdxAcronymSetInfo( N, "acro1", "Some text for acro1", acrindx ));
         else if(acrindx == 4)
            REQUIRE(gdx.gdxAcronymSetInfo( N, "acro2", "Some text for acro2", acrindx ));
      }

      REQUIRE_FALSE(gdx.gdxClose());
   }

   {
      TGXFileObj gdx;
      int ErrNr;
      REQUIRE(gdx.gdxOpenRead( tmpGdxFilename, ErrNr ));
      REQUIRE_FALSE(ErrNr);

      // the acronym names were stored in the file
      REQUIRE_EQ(2, gdx.gdxAcronymCount());
      int acrindx;
      std::array<char, GMS_SSSIZE> acrtext {}, acrname {};
      REQUIRE(gdx.gdxAcronymGetInfo( 1, acrname.data(), acrtext.data(), acrindx ));
      REQUIRE_EQ(std::string {"acro1"}, acrname.data());
      REQUIRE(gdx.gdxAcronymGetInfo( 2, acrname.data(), acrtext.data(), acrindx ));
      REQUIRE_EQ(std::string {"acro2"}, acrname.data());

      // give acronym indices using the name of the acronym
      REQUIRE(gdx.gdxAcronymSetInfo( 1, "acro1", "", 1000 ));
      REQUIRE(gdx.gdxAcronymSetInfo( 2, "acro2", "", 1001 ));

      // read the parameter; the acronyms now have the indices we provided
      gdxUelIndex_t UELs {};
      gdxValues_t Vals {};
      int NrRecs, FDim;
      REQUIRE(gdx.gdxDataReadRawStart( 1, NrRecs ));
      REQUIRE_EQ(5, NrRecs);
      const std::array expectedAcronyms {0, 1000, 0, 1001, 0};
      int N {};
      while(gdx.gdxDataReadRaw( UELs, Vals, FDim )) {
         REQUIRE_LT(N, 5);
         REQUIRE_EQ(N+1, UELs[0]);
         const int acr = gdx.gdxAcronymIndex( Vals[GMS_VAL_LEVEL] );
         REQUIRE_EQ(expectedAcronyms[N], acr);
         if(!acr)
            REQUIRE_EQ(static_cast<double>(N+1), Vals[GMS_VAL_LEVEL]);
         N++;
      }
      REQUIRE_EQ(5, N);
      REQUIRE(gdx.gdxDataReadDone());

      REQUIRE_FALSE(gdx.gdxClose());
   }

   std::filesystem::remove(tmpGdxFilename);
}

TEST_SUITE_END();

}