/*
 * GAMS - General Algebraic Modeling System GDX API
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

#include <array>
#include <numeric>
#include <string>

#include "strhash.hpp"
#include "tests/doctest.hpp"

using namespace std::literals::string_literals;
using namespace GDX_NS gdlib::strhash;

namespace tests::gdlibtests::strhashtests
{

TEST_SUITE_BEGIN( "gdlib::strhash" );

template<typename T>
void runTest( const std::array<int, 10> &nums )
{
   T shlst;
   // 0-based
   for( const int &n: nums )
   {
      auto s { 'i' + std::to_string( n ) };
      REQUIRE_EQ( n - 1, shlst.AddObject( s.c_str(), s.length(), n ) );
   }
   REQUIRE_EQ( 2, shlst.IndexOf( "i3" ) );
};

TEST_CASE( "Adding some set element names that are mapped to numbers" )
{
   std::array<int, 10> nums {};
   std::iota( nums.begin(), nums.end(), 1 );
   runTest<TXStrHashList<int>>( nums );
}

// Exposes the protected hash function, to check the premise of the next test
struct CaseSensitiveListWithHash : TXCSStrHashList<int> {
   using TXCSStrHashList<int>::Hash;
};

TEST_CASE( "Case-sensitive list keeps strings that differ only in case apart when their hashes collide" )
{
   // "abkqxhnmjt" and "AbkqXhNMjt" have the same case-sensitive hash in a small table (997 buckets), so AddObject
   // compares them with EntryEqual, which must not ignore case for TXCSStrHashList, but does for TXStrHashList 
   CaseSensitiveListWithHash shlst;
   const int n1 { shlst.Add( "abkqxhnmjt", 10 ) };
   REQUIRE_EQ( shlst.Hash( "abkqxhnmjt" ), shlst.Hash( "AbkqXhNMjt" ) );
   const int n2 { shlst.Add( "AbkqXhNMjt", 10 ) };
   REQUIRE_EQ( 0, n1 );
   REQUIRE_EQ( 1, n2 );
   REQUIRE_EQ( 2, shlst.Count() );
   REQUIRE_EQ( "abkqxhnmjt"s, shlst.GetString( n1 ) );
   REQUIRE_EQ( "AbkqXhNMjt"s, shlst.GetString( n2 ) );
   REQUIRE_EQ( n1, shlst.IndexOf( "abkqxhnmjt" ) );
   REQUIRE_EQ( n2, shlst.IndexOf( "AbkqXhNMjt" ) );
   // adding again finds the existing entries
   REQUIRE_EQ( n1, shlst.Add( "abkqxhnmjt", 10 ) );
   REQUIRE_EQ( n2, shlst.Add( "AbkqXhNMjt", 10 ) );

   // the case-insensitive list maps both to one entry
   TXStrHashList<int> cilst;
   REQUIRE_EQ( cilst.Add( "abkqxhnmjt", 10 ), cilst.Add( "AbkqXhNMjt", 10 ) );
   REQUIRE_EQ( 1, cilst.Count() );
}

TEST_SUITE_END();

}
