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

#include "p3utils.hpp"

#include <algorithm>               // for max, min
#include <array>                   // for array
#include <cassert>                 // for assert
#include <cmath>                   // for abs
#include <cstdlib>                 // for getenv, abs, realpath, setenv, uns...
#include <cstring>                 // for memset, strcpy, strlen, memmove
#include <filesystem>              // for path
#include <string>                  // for basic_string, operator+, string

#include "../gdlib/strutilx.hpp"     // for DblToStr
#include "../gdlib/utils.hpp"        // for in, trim, val

#include "math_p3.hpp"               // for IntPower
#include "p3platform.hpp"            // for tOSPlatform, OSPlatform, OSFileType
#include "sysutils_p3.hpp"           // for ExtractFilePath, ExcludeTrailingPa...
#include "p3io.hpp"

#if defined(_WIN32)
   // Windows
   // @aschnabel: it was __GNUC__, but it does not make sense with MINGW.
   // Changed it to __CYGWIN__, but I don't think we target this??
   #if defined(_MSC_VER)
      #pragma comment( lib, "iphlpapi.lib" )
      #pragma comment( lib, "Ws2_32.lib" )
      //#define _WINSOCK2API_
      //#define _WINSOCKAPI_ /* Prevent inclusion of winsock.h in windows.h */
   #endif
   #include <winsock2.h>
   #include <ws2tcpip.h>
   #include <windows.h>
   #include <io.h>
   #include <psapi.h> /* enough if we run on Windows 7 or later */
   #include <iphlpapi.h>
   #include <shlobj.h>
   #include <iptypes.h>
#else
   // Unix
   #include <limits.h>
   #include <sys/socket.h>
   #include <sys/utsname.h>
   #include <sys/stat.h>
   #if( defined( __linux__ ) || defined( __APPLE__ ) ) /* at least, maybe for others too */
      #include <net/if.h>
      #include <sys/ioctl.h>
      #if defined( __APPLE__ )
         #include <sys/proc_info.h>
         #include <sys/sysctl.h>
         #include <net/if_dl.h>
         #include <libproc.h>
      #endif

      #ifdef __linux__
         #include <sys/auxv.h> // for getauxval
      #endif
   #endif
   #include <netinet/in.h>
   #include <fcntl.h>
   #include <limits.h>
   #include <poll.h>
   #include <unistd.h>
#endif
#include "dtoaLoc.h"

#if __cplusplus >= 202002L
#include <format>
#endif

using namespace rtl::sysutils_p3;
using namespace rtl::p3platform;
using namespace std::literals::string_literals;
namespace fs = std::filesystem;
using utils::ui32;

// ==============================================================================================================
// Implementation
// ==============================================================================================================
namespace GDX_NS rtl::p3utils
{

constexpr p3pid_t pidSelf = INT_MAX;

#if !defined( _WIN32 )
static bool setEnvironmentVariableUnix( const std::string &name, const std::string &value = ""s )
{
   if( name.empty() ) return false;
   if( value.empty() )
   {
      // delete name from env
      unsetenv( name.c_str() );
      return true;
   }
   return !setenv( name.c_str(), value.c_str(), 1 );
}

[[maybe_unused]] static bool
setEnvironmentVariableUnix(std::string_view name, std::string_view value = std::string_view(""))
{
   if( name.empty() ) return false;
   const char *name_ = name.data();
   if( value.empty() )
   {
      // delete name from env
      unsetenv( name_ );
      return true;
   }
   return !setenv(name_ , value.data(), 1 );
}
#endif

// OH: not considered part of a state, it only make sense for executables
static std::vector<std::string> paramstr;

#if defined(__IN_CPPMEX__)
bool PrefixPath( std::string_view s )
{
   if( s.empty() )
      return true;
#if defined(_WIN32)
   size_t slen = s.length();
   DWORD plen = GetEnvironmentVariableA( "PATH", nullptr, 0 );
   auto p = std::make_unique_for_overwrite<char[]>( slen + plen + 1 );
   std::memcpy( p.get(), s.data(), slen );
   if( plen > 0 )
   {
      p[slen] = PathSep;
      auto tlen = GetEnvironmentVariableA( "PATH", p.get() + s.length() + 1, plen );
      assert( tlen == plen - 1 );
   }
   else
      p[slen] = '\0';
   return SetEnvironmentVariableA( "PATH", p.get() );
#else
   const char *tptr = std::getenv("PATH");
   const size_t plen = std::strlen(tptr), slen = s.length();
   auto p = std::make_unique_for_overwrite<char[]>(slen+1+plen+1);
   std::memcpy(p.get(), s.data(), slen);
   if(plen > 0)
   {
      p[slen] = PathSep;
      std::memcpy(p.get()+slen+1, tptr, plen);
      p[slen+1+plen] = '\0';
   }
   else
      p[slen] = '\0';
   return setEnvironmentVariableUnix( std::string_view("PATH"), p.get() );
#endif
}

bool PrefixPath( const fs::path &p )
{
   if( p.empty() )
      return true;
#if defined(_WIN32)

   std::wstring s = p.native();
   size_t slen = s.length();
   DWORD plen = GetEnvironmentVariableW( L"PATH", nullptr, 0 );
   auto v = std::make_unique_for_overwrite<wchar_t[]>( slen + plen + 1 );
   std::memcpy( v.get(), s.data(), slen * sizeof(wchar_t) );
   if( plen > 0 )
   {
      v[slen] = PathSep;
      auto tlen = GetEnvironmentVariableW( L"PATH", v.get() + s.length() + 1, plen );
      assert( tlen == plen - 1 );
   }
   else
      v[slen] = '\0';
   return SetEnvironmentVariableW( L"PATH", v.get() );
#else
   const char *tptr = std::getenv("PATH");
   const char *s = p.c_str();
   const size_t plen = std::strlen(tptr), slen = std::strlen(s);
   auto v = std::make_unique_for_overwrite<char[]>(slen+1+plen+1);
   std::memcpy(v.get(), s, slen);
   if(plen > 0)
   {
      v[slen] = PathSep;
      std::memcpy(v.get()+slen+1, tptr, plen);
      v[slen+1+plen] = '\0';
   }
   else
      v[slen] = '\0';
   return setEnvironmentVariableUnix( std::string_view("PATH"), v.get() );
#endif
}
#endif

bool P3SetEnv( const std::string &name, const std::string &val )
{
#if defined( _WIN32 )
   return SetEnvironmentVariableA( name.c_str(), val.c_str() );
#else
   return setEnvironmentVariableUnix( name, val );
#endif
}

#ifdef _WIN32
bool P3SetEnv( const std::wstring &name, const fs::path &p )
{
   return SetEnvironmentVariableW( name.c_str(), p.native().c_str() );
}
#endif

void P3UnSetEnv( const std::string &name )
{
#if defined( _WIN32 )
   SetEnvironmentVariableA( name.c_str(), nullptr );
#else
   setEnvironmentVariableUnix( name );
#endif
}

bool P3IsSetEnv( const std::string &name )
{
#if defined(_WIN32)
   return GetEnvironmentVariableA( name.c_str(), NULL, 0 );
#else
   return std::getenv( name.c_str() ) != nullptr;
#endif
}

bool P3SetEnvPC( const std::string &name, const char *val )
{
   return P3SetEnv( name, val );
}

std::string P3GetEnv( const std::string &name )
{
#if defined( _WIN32 )
   std::array<char, 1024> buf;
   GetEnvironmentVariableA( name.c_str(), buf.data(), static_cast<DWORD>( buf.size() ) );
   return buf.data();
#else
   const char *p = getenv( name.c_str() );
   return !p ? ""s : p;
#endif
}

// semantics identical to WinAPI GetEnvironmentVariable
uint32_t P3GetEnvPC( const std::string &name, char *buf, uint32_t bufSize )
{
#if defined( _WIN32 )
   return GetEnvironmentVariableA( name.c_str(), buf, bufSize );
#else
   const char *p = getenv( name.c_str() );
   if( !p ) return 0;// no match in the env
   const auto psiz = utils::ui32(strlen( p ) + 1);
   if( psiz <= bufSize )
   {
      // it fits: copy it over
      memmove( buf, p, psiz );
      return psiz - 1;
   }
   return psiz;
#endif
}

bool p3GetMemoryInfo( uint64_t &rss, uint64_t &vss )
{
#if defined( _WIN32 )
   PROCESS_MEMORY_COUNTERS info;
   const int ok = GetProcessMemoryInfo( GetCurrentProcess(), &info, sizeof( info ) );
   if( !ok )
      return false; /* failure */
   rss = static_cast<int64_t>( info.WorkingSetSize );
   vss = static_cast<int64_t>( info.PagefileUsage );
   return true; /* success */
#elif defined( __linux )
   size_t sz;
   FILE *fp = std::fopen( "/proc/self/statm", "r" );
   if( !fp )
      return false; /* failure */
   /* first two are VmSize, VmRSS */
   unsigned long urss = 0, uvss = 0;
   const int n = fscanf( fp, "%lu %lu", &uvss, &urss );
   std::fclose( fp );
   if( 2 != n )
      return false; /* failure */
   sz = sysconf( _SC_PAGESIZE );
   rss = sz * urss;
   vss = sz * uvss;
   return true; /* success */
#elif defined( __APPLE__ )
   int ret;
   struct proc_taskinfo procTaskInfo;
   ret = proc_pidinfo( (int) getpid(), PROC_PIDTASKINFO, 0,
                       (void *) &procTaskInfo, sizeof( procTaskInfo ) );
   if( ret < (int) sizeof( procTaskInfo ) )
      return false; /* failure */
   rss = (int64_t) procTaskInfo.pti_resident_size;
   vss = (int64_t) procTaskInfo.pti_virtual_size;
   return true; /* success */
#else
   throw std::runtime_error( "Unknown platform for getMemoryInfo!" );
   return false; /* fail */
#endif
}

bool p3GetMemoryInfoEx( p3pid_t pid, uint64_t &rss, uint64_t &vss )
{
   // TODO: do the reverse -> p3GetMemoryInfo calls p3GetMemoryInfoEx;
   if (pid == pidSelf) {
      return p3GetMemoryInfo(rss, vss);
   }

#if defined( _WIN32 )
   PROCESS_MEMORY_COUNTERS info;
   HANDLE h = OpenProcess (PROCESS_ALL_ACCESS, FALSE, pid);
   if (!h) { return false; }

   if (!GetProcessMemoryInfo( h, &info, sizeof( info ) )) {
      CloseHandle(h);
      return false; /* failure */
   }

   rss = static_cast<int64_t>( info.WorkingSetSize );
   vss = static_cast<int64_t>( info.PagefileUsage );

   CloseHandle(h);

   return true; /* success */

#elif defined( __linux )

   size_t sz;
   char buf[32];
   snprintf(buf, sizeof(buf), "/proc/%d/statm", pid);
   FILE *fp = std::fopen( buf, "r" );
   if( !fp )
      return false; /* failure */
   /* first two are VmSize, VmRSS */
   unsigned long urss, uvss;
   const int n = fscanf( fp, "%lu %lu", &uvss, &urss );
   std::fclose( fp );
   if( 2 != n )
      return false; /* failure */
   sz = sysconf( _SC_PAGESIZE );
   rss = sz * urss;
   vss = sz * uvss;
   return true; /* success */

#elif defined( __APPLE__ )

   int ret;
   struct proc_taskinfo procTaskInfo;
   ret = proc_pidinfo( pid, PROC_PIDTASKINFO, 0,
                       (void *) &procTaskInfo, sizeof( procTaskInfo ) );
   if( ret < (int) sizeof( procTaskInfo ) )
      return false; /* failure */
   rss = (int64_t) procTaskInfo.pti_resident_size;
   vss = (int64_t) procTaskInfo.pti_virtual_size;
   return true; /* success */
#else
   throw std::runtime_error( "Unknown platform for getMemoryInfoEx!" );
   return false; /* fail */
#endif
}
void p3SetConsoleTitle( const std::string &s )
{
#if defined( _WIN32 )
   SetConsoleTitleA( s.c_str() );
#else
   // do nothing for now on Unix-like platforms
#endif
}

void p3NoPopups()
{
#if defined( _WIN32 )
   SetErrorMode( SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX );
#else
   // do nothing for now on Unix-like platforms
#endif
}

std::string p3GetUserName()
{
#if defined( _WIN32 )
   auto res { "unknown"s };
   DWORD n {256};
   std::array<char, 256> userName {};
   if( GetUserNameA( userName.data(), &n ) )
      res.assign( userName.data() );
   return res;
#elif defined( __APPLE__ )
   char loginName[256];
   int rc = getlogin_r( loginName, sizeof( char ) * 256 );
   return !rc ? loginName : ""s;
#else
   char loginName[256];
   char *p = cuserid( loginName );
   return p ? p : ""s;
#endif
}

std::string p3GetComputerName()
{
#ifdef _WIN32
   std::string res { "unknown" };
   std::array<char, 256> computerName {};
   DWORD n = 256;
   if( GetComputerNameA( computerName.data(), &n ) )
      res.assign( computerName.data() );
   return res;
#else
   utsname uts {};
   const int rc = uname( &uts );
   return rc >= 0 ? uts.nodename : ""s;
#endif
}

bool p3SendDataMessage( const bool broadcast, const std::string &winTitle, const std::string &data )
{
#if defined(_WIN32)
   COPYDATASTRUCT cds { 0, static_cast<DWORD>( data.length() ) + 1, const_cast<char *>(data.c_str()) };
   if( broadcast )
      return SendMessageA( HWND_BROADCAST, WM_COPYDATA, 0, reinterpret_cast<LPARAM>( &cds ) );
   if(winTitle.empty())
      return false;
   HWND receiver { FindWindowA( nullptr, winTitle.c_str() ) };
   return receiver ? SendMessageA( receiver, WM_COPYDATA, 0, reinterpret_cast<LPARAM>( &cds ) ) : false;
#else
   return false;
#endif
}

#if defined(_WIN32)
// map the Windows codes returned by GetLastError to libc codes
// use when making Windows API calls with P3, since P3 ioresult-ish codes
// are expected to be libc codes on all platforms
static int win2c( int rc )
{
   int result;

   switch( rc )
   {
      case ERROR_FILE_NOT_FOUND:
      case ERROR_PATH_NOT_FOUND:
         result = ENOENT;
         break;
      case ERROR_TOO_MANY_OPEN_FILES:
         result = EMFILE;
         break;
      case ERROR_ACCESS_DENIED:
         result = EACCES;
         break;
      case ERROR_INVALID_HANDLE:
         result = EBADF;
         break;
      case ERROR_NOT_ENOUGH_MEMORY:
         result = ENOMEM;
         break;
      case ERROR_INVALID_ACCESS:
         result = EACCES;
         break;
      case ERROR_NO_MORE_FILES:
         result = ENFILE;
         break;
      case ERROR_SEEK_ON_DEVICE:
         result = ESPIPE;
         break;
      case ERROR_INVALID_PARAMETER:
      case ERROR_NEGATIVE_SEEK:
         result = EINVAL;
         break;
      default:
         result = 0; /* no guessing */
   }
   return result;
}

static constexpr std::array<DWORD, 3> accessMode {
        GENERIC_READ,
        GENERIC_WRITE,
        GENERIC_READ | GENERIC_WRITE };
// this works for GDX so we do it: it is kind of silly to use the
// shareMode var then but why not?
static constexpr std::array<DWORD, 3> shareMode {
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE };
static constexpr std::array<DWORD, 3> createHow {
        OPEN_EXISTING,
        CREATE_ALWAYS,
        OPEN_ALWAYS };

typedef BOOL( WINAPI *GetFileSizeEx_t )( HANDLE h, PLARGE_INTEGER fileSize );
GetFileSizeEx_t pGetFileSizeEx {};
int triedGetFileSizeEx {};

typedef BOOL( WINAPI *SetFilePointerEx_t )( HANDLE h, LARGE_INTEGER distance, PLARGE_INTEGER newPointer, DWORD whence );
SetFilePointerEx_t pSetFilePointerEx {};
int triedSetFilePointerEx {};

#endif

static inline bool p3IsValidHandle(const Tp3FileHandle h) {
#if defined( _WIN32 )
   return h && INVALID_HANDLE_VALUE != h;
#else
   return h > 0;
#endif
}

int p3FileOpen( const std::string &fName, Tp3FileOpenAction mode, Tp3FileHandle &h )
{
#if defined(_WIN32)
   HANDLE hFile {};

   const DWORD lowMode = mode & 3;
   if (3 == lowMode) {
      h = INVALID_HANDLE_VALUE;
      return ERROR_INVALID_PARAMETER;
   }

   if (fName.empty()) {
      if (p3OpenRead == mode)
         hFile = GetStdHandle(STD_INPUT_HANDLE);
      else if (p3OpenWrite == mode)
         hFile = GetStdHandle(STD_OUTPUT_HANDLE);
      else {
         h = INVALID_HANDLE_VALUE;
         return ERROR_INVALID_PARAMETER;
      }
   }
   else
   {
      hFile = CreateFileA ((isLongPath(fName) ? tryFixingLongPath( fName ) : fName).c_str(), accessMode[lowMode], shareMode[lowMode], nullptr,
                       createHow[lowMode], FILE_ATTRIBUTE_NORMAL, nullptr);
   }
   if( INVALID_HANDLE_VALUE == hFile )
   {
      h = INVALID_HANDLE_VALUE;
      int result = win2c( static_cast<int>( GetLastError() ) );
      if( 0 == result )
      { /* ouch: just pick a likely but non-specific code */
         result = EACCES;
      }
      return result;
   }
   h = hFile;
   return 0;
#else
   if (fName.empty()) {
      if (mode == Tp3FileOpenAction::p3OpenRead)
         h = STDIN_FILENO;
      else if (mode == Tp3FileOpenAction::p3OpenWrite)
         h = STDOUT_FILENO;
      else {
         h = 0;
         return -1;
      }
      return 0;
   }
   int flags = mode & 3;
   // write-only or read-write
   if (flags > 0)
      flags |= O_CREAT;
   if (flags & 1)
      flags |= O_TRUNC;
   const int fd = open(fName.c_str(), flags, 0666);
   if (-1 == fd) {
      h = 0;
      return errno;
   }
   int result = 0;
   // before calling this a success, check for directory on read-only
   struct stat statBuf {};
   if (p3OpenRead == mode) {
      if ( fstat( fd, &statBuf ) )
         result = errno;
      else if (S_ISDIR(statBuf.st_mode))
         result = EISDIR;
   }
   if (result) {
      close(fd);
      return result;
   }
   h = fd;
   return result;
#endif
}

int p3FileClose( Tp3FileHandle &h )
{
   if( !p3IsValidHandle( h ) ) return EBADF;
   int res{};
#if defined(_WIN32)
   if( !CloseHandle( h ) )
   {
      res = win2c( static_cast<int>(GetLastError()) );
      // ouch: just pick a likely but non-specific code
      if( !res )
         res = EIO;
   }
   h = INVALID_HANDLE_VALUE;
#else
   if( close( h ) )
      res = errno;
   h = 0;
#endif
   return res;
}

int p3FileGetSize( Tp3FileHandle fs, int64_t &fileSize )
{
   if( !p3IsValidHandle( fs ) ) return EBADF;
   int res {};
#if defined(_WIN32)
   bool frc;
   if (!triedGetFileSizeEx) {
      auto k32 { GetModuleHandleA( "kernel32" ) };
      pGetFileSizeEx = !k32 ? nullptr : (GetFileSizeEx_t) GetProcAddress(k32,"GetFileSizeEx");
      triedGetFileSizeEx = 1;
   }
   if (pGetFileSizeEx)
      frc = pGetFileSizeEx(fs, (PLARGE_INTEGER)&fileSize);
   else {
      DWORD tt;
      frc = GetFileSize(fs, &tt);
      fileSize = tt;
   }
   if(!frc) {
      res = win2c(static_cast<int>(GetLastError()));
      // ouch: just pick a likely but non-specific code
      if (!res)
         res = EACCES;
   }
#else
   struct stat statBuf {};
   if (fstat (fs, &statBuf))
      res = errno;
   else
      fileSize = statBuf.st_size;
#endif
   return res;
}

int p3FileRead( Tp3FileHandle h, char *buffer, uint32_t buflen, uint32_t &numRead )
{
   int res {};
#if defined(_WIN32)
   if( !ReadFile( h, buffer, buflen, (LPDWORD) &numRead, nullptr ) )
   {
      res = win2c( static_cast<int>(GetLastError()) );
      if( !res ) // ouch: just pick a likely but non-specific code
         res = EIO;
   }
#else
   if( const auto rc = read( h, buffer, buflen ); rc < 0 )
   {
      res = errno;
      numRead = 0;
   }
   else numRead = ui32(rc);
#endif
   return res;
}

int p3FileWrite( Tp3FileHandle h, const char *buffer, uint32_t buflen, uint32_t &numWritten )
{
   int res{};
#if defined( _WIN32 )
   if( !WriteFile( h, buffer, buflen, (LPDWORD) &numWritten, nullptr ) )
   {
      res = win2c( static_cast<int>(GetLastError()) );
      // ouch: just pick a likely but non-specific code
      if( !res )
         res = EIO;
   }
#else
   if ( const auto rc = write( h, buffer, buflen ); rc < 0) {
      res = errno;
      numWritten = 0;
   }
   else
      numWritten = ui32(rc);
#endif
   return res;
}

int p3FileSetPointer(Tp3FileHandle h, int64_t distance, int64_t &newPointer, uint32_t whence)
{
   if( !p3IsValidHandle( h ) ) return EBADF;
   int res {};
#if defined(_WIN32)
   if (!triedSetFilePointerEx) {
      const auto k32 { GetModuleHandleA( "kernel32" ) };
      pSetFilePointerEx = !k32 ? nullptr : (SetFilePointerEx_t) GetProcAddress(k32,"SetFilePointerEx");
      triedSetFilePointerEx = 1;
   }
   // declared as a union - compiler rejects a cast
   LARGE_INTEGER d;
   d.QuadPart = distance;
   bool frc;
   if (pSetFilePointerEx)
      frc = pSetFilePointerEx(h, d, (PLARGE_INTEGER) &newPointer, whence);
   else {
      DWORD trc = SetFilePointer(h, static_cast<LONG>(distance), nullptr, whence);
      if( trc == INVALID_SET_FILE_POINTER )
      {
         frc = false;
         newPointer = 0;
      }
      else {
         newPointer = trc;
         frc = true;
      }
   }
   if(!frc) {
      res = win2c( static_cast<int>(GetLastError()) );
      if (!res)
         res = EINVAL;
   }
#else
   int w;
   switch (whence) {
      case p3_FILE_BEGIN:
         w = SEEK_SET;
         break;
      case p3_FILE_CURRENT:
         w = SEEK_CUR;
         break;
      case p3_FILE_END:
         w = SEEK_END;
         break;
      default:
         return EINVAL;
   }
   // check if conversion to off_t loses info
   const auto offset = (off_t)distance;
   if( offset != distance )// only can happen on 32 bit machines?
      return EOVERFLOW;
   const off_t newPos = lseek (h, offset, w);
   if ((off_t)-1 == newPos)
      return errno;
   newPointer = newPos;
#endif
   return res;
}

int p3FileGetPointer(Tp3FileHandle h, int64_t &filePointer)
{
   if( !p3IsValidHandle( h ) ) return EBADF;
#if defined(_WIN32)
   if( !triedSetFilePointerEx )
   {
      const auto k32 {GetModuleHandleA( "kernel32" )};
      pSetFilePointerEx = !k32 ? nullptr : (SetFilePointerEx_t) GetProcAddress( k32, "SetFilePointerEx" );
      triedSetFilePointerEx = 1;
   }
   // declared as a union - compiler rejects a cast
   LARGE_INTEGER d;
   d.QuadPart = 0;
   bool frc;
   if( pSetFilePointerEx )
      frc = pSetFilePointerEx( h, d, (PLARGE_INTEGER) &filePointer, p3_FILE_CURRENT );
   else
   {
      DWORD trc = SetFilePointer( h, 0, nullptr, p3_FILE_CURRENT );
      if( INVALID_SET_FILE_POINTER == trc )
      {
         frc = false;
         filePointer = 0;
      }
      else
      {
         filePointer = trc;
         frc = true;
      }
   }

   if(!frc)
   {
      int res = win2c( static_cast<int>(GetLastError()) );
      if( !res )
         res = EINVAL;
      return res;
   }
#else
   const off_t newPos = lseek( h, 0, SEEK_CUR );
   if( static_cast<off_t>( -1 ) == newPos )
      return errno;
   filePointer = newPos;
#endif
   return 0;
}

/*
 * Get a list(of sorts) of directories to search for config / data / doc / etc files
 * by convention, the first element in this list is the writableLocation
 * return true if we follow this convention(i.e.p3WritableLocation succeeds), false otherwise
 *  But even on false, locCountand locNames are valid
 */
bool p3StandardLocations( Tp3Location locType, const std::string &appName, TLocNames &locNames, int &eCount )
{
   eCount = 0;
   locNames = { ""s };// { GetCurrentDir() };
   const bool res = p3WritableLocation( locType, appName, locNames.front() );
   if( p3Documents == locType ) return res;

   const bool isDataLoc { utils::in( locType, p3Data, p3AppData, p3AppLocalData ) };

   if( OSFileType() == OSFileWIN )
   {
      if( const bool isConfigLoc { utils::in( locType, p3Config, p3AppConfig ) };
         isConfigLoc || isDataLoc )
      {
         const std::string suffix = appName.empty() ? ""s : PathDelim + appName;
         locNames.emplace_back( "C:\\ProgramData" + suffix );
      }
      if( isDataLoc )
      {
         std::string execName;
         if( std::string msg;
             p3GetExecName( execName, msg ) )
         {
            eCount++;
            return res;
         }
         const std::string execPath { ExtractFilePath( execName ) };
         locNames.emplace_back( ExcludeTrailingPathDelimiter( execPath ) );
         locNames.emplace_back( execPath + "data"s );
         if( !appName.empty() ) locNames.emplace_back( locNames.back() + PathDelim + appName );
      }
   }
   else if( utils::in(OSPlatform(), OSDarwin_x64, OSDarwin_arm64) )
   {
      if( isDataLoc )
      {
         std::string msg { "/Library/Application Support"s + ( !appName.empty() ? "/" + appName : ""s ) };
         locNames.emplace_back( msg );
         std::string execName;
         if( p3GetExecName( execName, locNames.back() ) )
         {
            eCount++;
            return res;
         }
         if( const std::string execPath { ExcludeTrailingPathDelimiter( ExtractFilePath( execName ) ) };
            LastDelimiter( "/", execPath ) >= 1 ) locNames.emplace_back( ExtractFilePath( execPath ) + "Resources"s );
         else
            eCount++;
      }
   }
   else
   {// neither Windows nor Mac, right now this must be Linux
      // bool  isPlainConfigLoc { p3Config == locType };
      const bool isAppConfigLoc { p3AppConfig == locType };
      std::array<char, 256> buf {};
      const auto bufLen = P3GetEnvPC( isDataLoc ? "XDG_DATA_DIRS"s : "XDG_CONFIG_DIRS"s, buf.data(), static_cast<uint32_t>(buf.size()) );
      if( bufLen >= buf.size() )
      {// too much to handle
         eCount++;
         return res;
      }
      if( bufLen > 0 )
      {// we got something
         const std::string msg = ( isAppConfigLoc || isDataLoc ) && !appName.empty() ? "/"s + appName : ""s;
         int end {}, start {};
         do {
            while( buf[end] != '\0' && buf[end] != ':' ) end++;
            buf[end] = '\0';
            if( const int n = end - start; n > 0 )
            {
               if( locNames.size() >= NLocNames )
                  eCount++;
               else
                  locNames.emplace_back( ""s + &buf[start] + msg );
            }
            end++;
            start = end;
         } while( start <= static_cast<int>( bufLen ) );
      }
      else
      {
         std::string prefix { "/etc/xdg" };
         const std::string suffix { ( isDataLoc || isAppConfigLoc ) && !appName.empty() ? "/"s + appName : ""s };
         if( isDataLoc )
         {
            prefix = "/usr/local/share";
            locNames.emplace_back( prefix + suffix );
            prefix = "/usr/share";
         }
         locNames.emplace_back( prefix + suffix );
      }
   }
   return res;
}

#ifndef _WIN32
// set s := ${HOME} + dd1 + dd2
// return true success, false on failure (e.g. too long or HOME not set)
static bool homePlus( const std::string &dd1, const std::string &dd2, std::string &s )
{
   std::array<char, 256> buf;
   auto len {P3GetEnvPC("HOME"s, buf.data(), buf.size())};
   if(!len || len >= buf.size()) return false;
   s.reserve(len+dd1.length()+dd2.length());
   s.assign(buf.data());
   s += dd1 + dd2;
   return true;
}
#endif

#if defined(__MINGW32__) || defined(__MINGW64__)
bool p3WritableLocation( Tp3Location locType, const std::string &appName, std::string &locName ) { return false; }
#else
/*
 * Get the name of the directory to write config/data/doc/etc files to
 * return true on success (i.e. we can construct the name), false on failure
 */
bool p3WritableLocation( Tp3Location locType, const std::string &appName, std::string &locName )
{
#ifdef _WIN32
   locName.clear();
   if( utils::in( locType, p3Config, p3AppConfig, p3Data, p3AppLocalData ) )
      locName = QueryEnvironmentVariable( "LOCALAPPDATA" );
   else if( locType == p3AppData )
      locName = QueryEnvironmentVariable( "APPDATA" );
   else if( locType == p3Documents )
   {
      PWCHAR wideBuf;
      if( SHGetKnownFolderPath( FOLDERID_Documents, 0, nullptr, &wideBuf ) == S_OK )
      {
         std::array<char, 256> buf {};
         size_t charCount {};
         wcstombs_s( &charCount, buf.data(), buf.size(), wideBuf, _TRUNCATE );
         locName.assign( buf.data() );
      }
   }
   if( !locName.empty() && !appName.empty() && utils::in( locType, p3Config, p3AppConfig, p3Data, p3AppData, p3AppLocalData ) )
      locName += PathDelim + appName;
   return !locName.empty();
#else
   std::string dd = appName.empty() ? ""s : PathDelim + appName;

   if( utils::in(OSPlatform(), p3platform::OSDarwin_x64, p3platform::OSDarwin_arm64) )
   {
      if( p3Config == locType )
      {
         if( !homePlus( "/Library/Preferences"s, ""s, locName ) )
            return false;
      }
      else if( p3AppConfig == locType )
      {
         if( !homePlus( "/Library/Preferences"s, dd, locName ) )
            return false;
      }
      else if( utils::in( locType, p3Data, p3AppData, p3AppLocalData ) )
      {
         if( !homePlus( "/Library/Application Support"s, dd, locName ) )
            return false;
      }
      else if( p3Documents == locType )
      {
         if( !homePlus( "/Documents"s, ""s, locName ) )
            return false;
      }
      else
         return false;
      return true;
   }
   else
   {
      // everything neither Windows nor macOS: only Linux in July 2022
      if( p3Config == locType || p3AppConfig == locType )
      {
         locName = QueryEnvironmentVariable( "XDG_CONFIG_HOME" );
         if( locName.empty() && !homePlus( "/.config", dd, locName ) ) return false;
      }
      else if( utils::in( locType, p3Data, p3AppData, p3AppLocalData ) )
      {
         locName = QueryEnvironmentVariable( "XDG_DATA_HOME" );
         if( locName.empty() && !homePlus( "/.local/share", dd, locName ) ) return false;
      }
      else if( locType == p3Documents )
      {
         if( !homePlus( "/Documents", dd, locName ) ) return false;
      }
      else
         return false;
      return true;
   }
#endif
}
#endif // MINGW

#if __cplusplus >= 202002L
static int GetExecNameUnix( fs::path &execPath, std::string &msg )
{
   int rc { 8 };
#if defined( __APPLE__ )
   char execBuf[PROC_PIDPATHINFO_MAXSIZE];
   auto pid = getpid();
   int k = proc_pidpath( pid, execBuf, sizeof( execBuf ) );
   if( k <= 0 )
   {
      msg = std::format("proc_pidpath(pid={},...) failed: {}", pid, SysErrorMessage(errno));
      execPath.clear();
      rc = 4;
   }
   else
   {
      execPath.assign( execBuf );
      rc = 0;
   }


#elif defined( __linux__ )
   char execBuf[PATH_MAX];
   auto ssz = readlink( "/proc/self/exe", execBuf, sizeof( execBuf ));
   if( ssz < 0 || (size_t)ssz >= sizeof( execBuf ))
   {
      /* Some container do not mount /proc */
      const char *exec_path = (const char *)getauxval(AT_EXECFN);
      int errno_ = errno;
      if (exec_path) {
         // this form of realpath is more robust, see man realpath
         char *execName = realpath(exec_path, nullptr);

         if (execName) {
            execPath.assign( execName );
            free(execName);
            rc = 0;
         } else {
            msg = "both readlink(/proc/self/exe,...) and getauxval failed";
            if (ssz == -1) {
               msg += ": " + SysErrorMessage(errno_);
            }
            rc = 4;
         }

      }
      else
      {
         msg = std::format("readlink(/proc/self/exe,...) failed: {}", SysErrorMessage(errno));
         execPath.clear();
         rc = 4;
      }
   }
   else
   {
      // man 3p readlink has
      // "Conforming applications should not assume that the returned contents of the
      // symbolic link are null-terminated."
      execBuf[ssz] = '\0';
      execPath.assign( execBuf );
      rc = 0;
   }
#else
   execPath.clear();
   msg.assign("not implemented for this platform");
#endif
   return rc;
}

int p3GetExecName( fs::path &execNameFull, std::string &msg )
{
   execNameFull.clear();
#if defined( _WIN32 )
   WCHAR pathText[MAX_PATH];

   DWORD res = GetModuleFileNameW( nullptr, pathText, MAX_PATH );

   if (!res) {
      msg = "GetModuleFileNameW call failed: " + std::to_string(GetLastError());
      return 3;
   }

   if (res >= MAX_PATH) {
      std::wstring pathTestLong { 32768 };
      res = GetModuleFileNameW( nullptr, pathTestLong.data(), (DWORD)pathTestLong.size());

      if (res >= 32768) {
          msg = "GetModuleFileNameW call failed with buffer size " + std::to_string(pathTestLong.size());
         return 3;
      }

      execNameFull.assign(pathTestLong);
   } else {
      execNameFull.assign(pathText);
   }

   msg.clear();
   return 0;
#else
   msg = "P3: not yet implemented";
   return GetExecNameUnix( execNameFull, msg );
#endif
}

#ifdef __linux__
#include <pwd.h>
#include <unistd.h>

/**
 * @brief Get a subdirectory in a $HOME-like directory
 *
 * The "home" dir is obtained as follows
 * 1. If $HOME is defined, use it
 * 2. Else if a home is available via /etc/passwd, use it
 *
 * If any of the above succeeds, return homedir / subdir / appName
 *
 * 3. Else return "/var/tmp/appName-uid/subdir"
 *
 * @param subdir    the subdir
 * @param appName   the application name
 *
 * @return          the desired subdirectory
 */
static fs::path getHomeLikeSubdir(const fs::path & subdir, std::u8string_view appName)
{
   std::u8string home = QueryEnvironmentVariable(u8"HOME");
   if (!home.empty()) {
      return fs::path(home) / subdir;
   }

   struct passwd *pw = getpwuid(getuid());

   // Check if entry exists and pw_dir is non-empty
   if (pw && pw->pw_dir && pw->pw_dir[0] != '\0') {
      return fs::path(pw->pw_dir) / subdir;
   }

   fs::path appDir { std::u8string(appName) + std::u8string(u8"-") + to_u8string(std::to_string(getuid()).c_str()) };
   return fs::path("/var/tmp") / appDir / subdir;
}

#endif

/*
 * Get the name of the directory to write config/data/doc/etc files to
 * return true on success (i.e. we can construct the name), false on failure
 */
bool p3WritableLocation( Tp3Location locType, const std::u8string &appName, fs::path &locName )
{
#ifdef _WIN32
   locName.clear();

   KNOWNFOLDERID folderId;
   if( utils::in( locType, p3Config, p3AppConfig, p3Data, p3AppLocalData ) )
      folderId = FOLDERID_LocalAppData; // %LOCALAPPDATA%
   else if( locType == p3AppData )
      folderId = FOLDERID_RoamingAppData; // %APPDATA%
   else if( locType == p3Documents )
      folderId = FOLDERID_Documents;
   else
      throw std::runtime_error("Unhandled location value " + std::to_string(locType));

   PWCHAR wideBuf;
   if( SHGetKnownFolderPath( folderId, 0, nullptr, &wideBuf ) == S_OK )
   {
      locName = fs::path(wideBuf);

   } // TODO: deal with failure
   CoTaskMemFree(wideBuf);

   // FIXME: cleanup the mess here: in gdlib::gamsdirs::GMSDataLocations we do this
   // for p3Documents
   if( !locName.empty() && !appName.empty() && utils::in( locType, p3Config, p3AppConfig, p3Data, p3AppData, p3AppLocalData ) )
      locName /= appName;
   return !locName.empty();

#elif defined( __APPLE__ )

      std::u8string home = QueryEnvironmentVariable(u8"HOME");
      if (home.empty()) { return false; }
      locName = fs::path(home);

      if( p3Config == locType ) {
         locName /= "Library/Preferences";
      } else if( p3AppConfig == locType ) {
         locName /= "Library/Preferences";
         locName /= appName;
      } else if( utils::in( locType, p3Data, p3AppData, p3AppLocalData ) ) {
         locName /= "Library/Application Support";
         locName /= appName;
      } else if( p3Documents == locType ) {
         locName /= "Documents";
      } else {
         return false;
      }

      return true;

#else

      // everything neither Windows nor macOS: only Linux in July 2022
      // see https://specifications.freedesktop.org/basedir/latest/
      if( p3Config == locType || p3AppConfig == locType ) {

         std::u8string cfgHomeDir = QueryEnvironmentVariable(u8"XDG_CONFIG_HOME");
         if (!cfgHomeDir.empty()) {
            locName = std::move(fs::path(cfgHomeDir));
         }  else {
            locName = getHomeLikeSubdir(".config", appName);
         // FIXME: remove this
         if (p3AppConfig == locType) { locName /= appName; }
         }

         // FIXME: current GAMS behavior is a BUG
         if (false && p3AppConfig == locType) {
            locName /= appName;
         }

      }
      else if( utils::in( locType, p3Data, p3AppData, p3AppLocalData ) )
      {
         std::u8string dataHomeDir = QueryEnvironmentVariable( u8"XDG_DATA_HOME" );
         if (!dataHomeDir.empty()) {
            locName = fs::path(dataHomeDir);
            // FIXME: current GAMS behavior is a BUG
            if (false && locType != p3Data) locName /= appName;
         } else {
            locName = getHomeLikeSubdir(fs::path(".local/share") / appName, appName);
         }
      }
      else if( locType == p3Documents )
      {
         locName = getHomeLikeSubdir(fs::path("Documents") / appName, appName);
      }
      else
         return false;

   return true;
#endif
}

/*
 * Get a list(of sorts) of directories to search for config / data / doc / etc files
 * by convention, the first element in this list is the writableLocation
 * return true if we follow this convention(i.e.p3WritableLocation succeeds), false otherwise
 *  But even on false, locCount and locNames are valid
 */
bool p3StandardLocations(Tp3Location locType, const std::u8string &appName,
                         locpath_t &locNames, int &eCount )
{
   eCount = 0;
   locNames = { u8"" };// { GetCurrentDir() };
   const bool res = p3WritableLocation( locType, appName, locNames.front() );
   if( p3Documents == locType ) return res;

   const bool isDataLoc { utils::in( locType, p3Data, p3AppData, p3AppLocalData ) };

#ifdef _WIN32
   if( const bool isConfigLoc { utils::in( locType, p3Config, p3AppConfig ) };
      isConfigLoc || isDataLoc ) {
      PWSTR pathText = nullptr;
      if (SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &pathText) == S_OK) {
         locNames.emplace_back(fs::path(pathText) / appName);
      }
      CoTaskMemFree(pathText);
   }

   if( isDataLoc ) {
      fs::path execName {};
      if( std::string msg; p3GetExecName( execName, msg ) ) {
         eCount++;
         return res;
      }

      fs::path execParentPath { execName.parent_path() };
      locNames.emplace_back( execParentPath );
      execParentPath /= "data";
      locNames.emplace_back( execParentPath );
      if( !appName.empty() ) locNames.emplace_back( execParentPath / appName );
   }
#elif defined(__APPLE__)
   // NOTE: in p3pas, this was condtional on isDataLoc; however this makes no sense

   locNames.emplace_back( fs::path("/Library/Application Support") / appName );

   fs::path execName {};
   if( std::string msg; p3GetExecName( execName, msg ) ) {
      eCount++;
      return res;
   }

   fs::path execParentPath { execName.parent_path() };
   if( LastDelimiter( "/", execParentPath.string() ) >= 1 )
      locNames.emplace_back( execParentPath.parent_path() / "Resources" );
   else
      eCount++;
#else
   // neither Windows nor Mac, right now this must be Linux
   // see https://specifications.freedesktop.org/basedir/latest/
   // bool  isPlainConfigLoc { p3Config == locType };
   const bool isAppConfigLoc { p3AppConfig == locType };
   std::u8string xdgDir = isDataLoc ? QueryEnvironmentVariable(u8"XDG_DATA_DIRS") :
                                      QueryEnvironmentVariable(u8"XDG_CONFIG_DIRS");

   if( !xdgDir.empty() ) {

      const std::u8string empty{}, &suffix { ( isDataLoc || isAppConfigLoc ) ? appName : empty };
      size_t start = 0, pos, sz = xdgDir.size();
      do {
         pos = xdgDir.find_first_of(':', start);
         if (pos > start) {
            locNames.emplace_back( fs::path(xdgDir.substr(start, pos-start)) / suffix );
         }
         start = pos+1;
      } while (pos < sz-1);

   }
   else
   {
      const std::u8string empty{}, &suffix { ( isDataLoc || isAppConfigLoc ) ? appName : empty };
      if( isDataLoc )
      {
         locNames.emplace_back( fs::path("/usr/local/share") / suffix );
         locNames.emplace_back( fs::path("/usr/share") / suffix);
      } else {
         locNames.emplace_back( fs::path("/etc/xdg") / suffix );
         locNames.emplace_back( fs::path("/etc") / suffix ); // OH addition
      }
   }
#endif
   return res;
}

#endif


static inline std::string repeatChar( const int n, const char c )
{
   return n > 0 ? std::string( n, c ) : ""s;
}

static inline std::string zeros( const int n )
{
   return repeatChar( n, '0' );
}

int p3Chmod( const std::string &path, int mode )
{
#if !defined( _WIN32 )
   return chmod( path.c_str(), mode );
#endif
   return 0;
}

double RealTrunc( double x )
{
   return std::trunc( x );
}

double RealRound( double x )
{
   return std::trunc( x + 0.5 * ( x >= 0 ? 1.0 : -1.0 ) );
}

//constexpr int MAXDIGITS = 17;// at most this many decimal digits from a double
/*constexpr std::array<double, MAXDIGITS + 1> tenPow {
        1e00, 1e01, 1e02, 1e03, 1e04, 1e05, 1e06, 1e07, 1e08, 1e09,
        1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17 };*/
//constexpr int MINTWOS = 4;
//constexpr int MAXTWOS = 8;
//const std::array<int, MAXTWOS - MINTWOS + 1> twoPow { 16, 32, 64, 128, 256 };
//constexpr std::array<double, MAXTWOS - MINTWOS + 1> tenTwoPow { 1e16, 1e32, 1e64, 1e128, 1e256 };

bool delphiGetDecDigits( double y, int mode, int nDigits, std::string &digits, int &decPos, int &minusCnt )
{
   // ...
   // TODO: Implement me!
   throw std::runtime_error("Not fully implemented yet!");
   return false;
}

bool p3GetDecDigits( const double y, const int mode, const int nDigits, std::string &digits, int &decPos, int &minusCnt )
{
   std::array<char, 256> buf;
   char *pend;
   const auto p = dtoaLoc( y, mode, nDigits, buf.data(), buf.size() * sizeof( char ), &decPos, &minusCnt, &pend );
   if( !p )
      return false;
   //int totdig = pend - p;
   minusCnt = !!minusCnt;// 1 if negative, 0 otherwise
   digits.assign( p );
   return true;
}

// given a positive double y = d.dddEs{eval} (s = +/-)
// return count of digits required to display exponent eval
static int getCntGuess(double y)
{
   if( y >= 1e100 )
      return 3;
   // else if y >= 1e-99 then
   if( y >= 1.0e-99 )
      return 2;
   return 3;
}

// produce info about the exponent in scientific notation
// for given exponent E, return the number of base-10 digits representing E
// and also the digits themselves in s
// minLen is the minimum number of digits to generate
// E is assumed to be non-negative
static int digitRep( int E, int minLen, std::string &s )
{
   int k {E};
   s.clear();
   s += (char) ( '0' + k % 10 );
   int result { 1 };
   if( E < 10 && result >= minLen )
      return result;
   k /= 10;
   s = ""s + (char)( '0' + k % 10 ) + s;
   result++;
   if( E < 100 && result >= minLen )
      return result;
   k /= 10;
   s = ""s + (char) ( '0' + k % 10 ) + s;
   result++;
   return result;
}

std::string p3FloatToEfmt( double x, int width, int decimals )
{
   std::string result { "*****"s }; // bad call
   if (width < 6 || decimals < 0)
   {
      if( utils::in( width, 1, 4 ) )
         result.resize( width );
      return result;
   }

   if(x == 0.0)
   {
      int eDigCnt = 2;
      int nDigits = std::min<int>( decimals + 1, width - 4 - eDigCnt );
      nDigits = std::min<int>( nDigits, 16 ); // no point to ask for or show more than 16 total for zero
      return nDigits <= 0 ? " 0E+00"s : " 0."s + zeros(nDigits - 1 ) + "E+00"s; // shave off the decimal point
   }

   std::string res;
   double xAbs;

   if (x < 0)
   {
      xAbs = -x;
      res = "-"s;
   }
   else
   {
      xAbs = x;
      res = " "s;
   }

   int   eDigCntGuess { getCntGuess( xAbs ) },
         eDigCnt { eDigCntGuess },
         nDigits { std::min<int>( decimals + 1, width - 4 - eDigCnt ) };
   nDigits = std::min<int>( nDigits, 17 ); // no point to ask for or show more than 17 total
   int digMode { 4 };
   std::string digits;
   int decPos, minusCnt;
   [[maybe_unused]] bool brc { p3GetDecDigits( xAbs, digMode, nDigits, digits, decPos, minusCnt ) };
   assert( brc && "getDecDigits failed" );
   assert( decPos < 999 && "Input xAbs is not finite" );
   int digCnt { static_cast<int>( digits.length() ) };
   int eVal { decPos - 1 }; // [ /-]d.DDDDDE+{eVal}
   bool eValNeg { eVal < 0 };
   if( eValNeg )
      eVal = -eVal;
   std::string eDigits;
   eDigCnt = digitRep( eVal, 2, eDigits );
   if (eDigCntGuess != eDigCnt) // this is quite unusual
   {
      if (!eValNeg)
      {
         // we only get here going from 9.99999e99 -> 1.e100 or similar
         assert( eDigCntGuess + 1 == eDigCnt && "Bogus eDigCnt in positive eVal case" );
         nDigits = std::min<int>( decimals + 1, width - 4 - eDigCnt );
      }
      else
      {
         // we only get here going from 9.99999e-100 -> 1.e-99 or similar
         assert( eDigCntGuess - 1 == eDigCnt && "Bogus eDigCnt in positive eVal case" );
         nDigits = std::min<int>( decimals + 1, width - 4 - eDigCnt );
      }
   }

   // if we asked for 17 but did not get that many, pretend we asked for 16
   if( 17 == nDigits && digCnt < nDigits )
      nDigits--;
   if (nDigits > 0) // good case: we know we will not exceed specified width
   {
      res += digits[0] + "."s + digits.substr( 1, digCnt );
      if( nDigits > digCnt ) // zero-fill needed
         res += zeros(nDigits - digCnt );
      res += "E"s + ( eValNeg ? '-' : '+' ) + eDigits;
      result = res;
   }
   else // see if we can pack it in by cutting corners
   {
      res += digits[0] + "E"s + ( eValNeg ? '-' : '+' ) + eDigits;
      if( static_cast<int>( res.length() ) <= width )
         result = res;
   }
   return result;
}

// return digits of input i64, with trailing zeros removed
// i64 is assumed to contain a positive int < 1e17
std::string getDigits( const int64_t i64 )
{
   constexpr int M = 100000000, LOGM = 8;
   auto i = static_cast<int>( i64 );
   if( i == i64 ) return IntToStr( i );
   i = static_cast<int>( i64 % M );
   std::string s = IntToStr( i );
   i = LOGM - static_cast<int>( s.length() );
   if( i > 0 ) s = std::string( i, '0' ) + s;
   i = static_cast<int>( i64 / M );
   std::string res = IntToStr( i ) + s;
   // strip trailing zeros
   for( i = static_cast<int>( res.length() ) - 1; i >= 1 && res.back() == '0'; i-- )
      res.pop_back();
   return res;
}

template<typename T>
T myMin( T a, T b )
{
   return a < b ? a : b;
}

// FIXME: AS: This seems slow.
std::string FloatToE( const double y, int decimals )
{
   auto myRoundTo = []( const double x, const int i ) -> double {
      const double zeroFive = 0.5 * ( x > 0.0 ? 1.0 : -1.0 );
      if( !i ) return std::trunc( x + zeroFive );
      if( i > 0 )
      {
         // use positive power of 10 to avoid roundoff error in z
         const double z { math_p3::IntPower( 10, i ) };
         return std::trunc( x * z + zeroFive ) / z;
      }
      const double z { math_p3::IntPower( 10, -i ) };
      return std::trunc( x / z + zeroFive ) * z;
   };

   /* FloatToE */

   double x { std::abs( y ) };
   if( x != 0.0 )
   {
      int n {};
      while( x >= 10.0 )
      {
         n++;
         x /= 10.0;
      }
      while( x < 1.0 )
      {
         n--;
         x *= 10.0;
      }
      x = myRoundTo( x, decimals ) * math_p3::IntPower( 10.0, n );
   }
   //std::string s { gdlib::strutilx::DblToStr( x ) };
   std::array<char, 255> sbuf {};
   size_t eLen;
   p3io::P3_Str_dd0( x, sbuf.data(), 255, &eLen );
   std::string s { sbuf.data() };

   // edit and fix sign
   int k = LastDelimiter( "+-", s );
   auto j = s.find( '.' );
   decimals = std::min<int>( k - static_cast<int>(j) - 2, decimals );
   std::string res { "  " };
   if( y < 0 ) res[1] = '-';
   res += s.substr( j - 1, decimals + 2 ) + "E"s + s[k];
   int e, i;
   utils::val( s.substr( k, 5 ), e, i );
   e = std::abs( e );
   return res + ( e > 99 ? IntToStr( e ) : s.substr( s.length() - 2, 2 ) );
}

std::string ParamStrZero()
{
   return paramstr.front();
}

std::string ParamStr( const int index )
{
   return index >= 0 && index < static_cast<int>( paramstr.size() ) ? paramstr[index] : ""s;
}

int ParamStrCount()
{
   return static_cast<int>(paramstr.size());
}

std::string loadPathVarName()
{
   switch( OSPlatform() )
   {
      case OSDarwin_x64:
      case OSDarwin_arm64:
         return "DYLD_LIBRARY_PATH"s;
      case OSLinux86_64:
      case OSLinux_arm64:
         return "LD_LIBRARY_PATH";
      default:
         return {};
   }
}

/*
     * Prefix the directory provided to the load path for shared objects.
     * On Windows, this routine does nothing, since there is no load path
     * if the argument is empty, we use the application directory as
     * taken from paramStr(0) returns true on success, false on failure
     */
bool PrefixLoadPath( const std::string &dir )
{
#if defined( _WIN32 )
   return false;
#else
   std::string s { dir.empty() ? ExcludeTrailingPathDelimiter( ( ExtractFilePath( ParamStrZero() ) ) ) : dir },
           ldPath = loadPathVarName();
   if( ldPath.empty() ) return true;
   const char *tptr { getenv( ldPath.c_str() ) };
   return setEnvironmentVariableUnix( ldPath, s + ( tptr ? ""s + PathSep + tptr : ""s ) );
#endif
}

/**
     * PrefixEnv: prefix the directory name dir to the environment variable evName,
     * if dir is not already the first directory in the list
     * returns true on success (prefixing worked or already there), false on failure
     */
bool PrefixEnv( const std::string &dir, const std::string &evName )
{
   std::string trimDir { utils::trim( dir ) };
   if( trimDir.empty() ) return true;
#if defined( _WIN32 )
   auto evSiz = GetEnvironmentVariableA( evName.c_str(), nullptr, 0 );
   if( !evSiz )// not set? just set it!
      return SetEnvironmentVariableA( evName.c_str(), trimDir.c_str() );
   std::vector<char> pPtr( evSiz );
   auto evLen = GetEnvironmentVariableA( evName.c_str(), pPtr.data(), evSiz );
   assert( evLen == evSiz - 1 && "PrefixEnv: strange GetEnvironmentVariable" );
   char *opPtr = pPtr.data();
   while( opPtr[0] != '\0' )
   {
      if( opPtr[0] != ' ' ) break;
      opPtr++;
      evLen--;
   }
   // if empty, just set it
   if( '\0' == opPtr[0] ) return SetEnvironmentVariableA( evName.c_str(), trimDir.c_str() );
   // check if dir is the first element
   if( ( evLen == trimDir.length() && std::string( opPtr ) == trimDir ) || ( evLen > trimDir.length() && PathSep == opPtr[trimDir.length()] && std::string( opPtr ).substr( 0, trimDir.length() ) == trimDir ) )
      return true;// evName already starts with dir
   std::string tPtr { trimDir + PathSep + opPtr };
   return SetEnvironmentVariableA( evName.c_str(), tPtr.c_str() );
#else
   const auto tptrBuf = getenv( evName.c_str() );
   if( !tptrBuf || tptrBuf[0] == '\0' ) // fail or empty
      return setEnvironmentVariableUnix( evName, dir );
   std::string tptr {tptrBuf};
   if( tptr.length() >= trimDir.length()
      && dir == tptr
      && ( tptr.length() == trimDir.length() || tptr[trimDir.length()] == PathSep ) )
      return true;
   return setEnvironmentVariableUnix( evName, dir + PathSep + tptr );
#endif
}

#if !defined(_WIN32)
char *safecat( char *dst, size_t dstSiz, char *end, const char *src );

// Steve's routines from 23 Aug 2001 (3nd version)

/* Like strcat(dst, src), but with a size guard and some efficiency.
 * It returns a pointer to the terminating null byte, like stpcpy
 * Assumptions:
 *   dst & src are non-NULL and non-overlapping
 *   dstSiz is the allocated size of dst
 *   to get a nice result, end should point to the terminating null byte
 *     of dst, or at least somewhere in dst.
 * If strlen(dst) + strlen(src) + 1 > dstSiz, returns NULL
 * otherwise, does strcat(dst,src) and returns (dst + strlen(dst))
 */
char *safecat( char *dst, size_t dstSiz, char *end, const char *src )
{
   size_t srcLen;
   size_t used;

   if ((NULL == end) || (dst > end) || (end >= dst+dstSiz))
      return NULL;
   if (*end) {                   /* push to the end */
      used = end - dst;
      end += strnlen (end, dstSiz - used);
      if (end >= dst+dstSiz)      /* end is already too long */
         return NULL;
   }
   used = end - dst;
   srcLen = strnlen (src, dstSiz - used);
   if (used + srcLen >= dstSiz)     /* result too long */
      return NULL;
   return stpcpy (end, src);
}

/* followSymLink ():
 * replace input pathname (potentially a symlink) with actual file
 * returns:
 *   0      on success, or if input not a symlink
 *   errno  on failure
 */
static int
followSymLink (char absPathName[], const size_t absPathSiz)
{
   char newPathName[PATH_MAX];
   const auto rc = readlink (absPathName, newPathName, sizeof(newPathName));
   if (-1 == rc) {
      if (EINVAL == errno) {
         return 0;                 /* not a symlink */
      }
      return errno;
   }
   if( rc >= (long int)sizeof( newPathName ) )
   { /* result buffer too small */
      return ENAMETOOLONG;
   }
   /* the symlink was successfully followed,
    * and the contents fit into newPathName
    */
   newPathName[rc] = '\0';
   char *end = absPathName;            /* prep to overwrite completely */
   if ('/' == newPathName[0]) {  /* just copy it */
      /* end is already set for this */
   }
   else {                        /* if there is a slash, append after it */
      char *p = strrchr(absPathName, '/');
      if (p) {
         end = p + 1;
      }
   }
   *end = '\0';
   end = safecat (absPathName, absPathSiz, end, newPathName);
   if ( !end)
      return ENAMETOOLONG;

   return 0;
} /* followSymLink */

/* getAbsPath ():
 * given a path to a file, returns the absolute path
 * it assumes the file has a slash in it, i.e. its position
 * relative to the current dir is specified explicitly
 * return:
 *    absPath   on success
 *    NULL      on failure
 */
static char *
getAbsPath (char absPath[], const size_t absPathSiz, const char *fname)
{
   char *end {};

   if ('/' == fname[0]) { /* easiest case: path name absolute already */
      *absPath = '\0';
      end = safecat (absPath, absPathSiz, absPath, fname);
   }
   else {                        /* argument is relative to cwd */
      if (!getcwd(absPath, absPathSiz)) {
         *absPath = '\0';
         return nullptr;
      }
      if ('.' == fname[0] && '/' == fname[1]) {
         end = safecat (absPath, absPathSiz, absPath, fname+1);
      }
      else {
         end = safecat (absPath, absPathSiz, absPath, "/");
         end = safecat (absPath, absPathSiz, end, fname);
      }
   } /* relative path */

   return !end ? nullptr : absPath;
} /* getAbsPath */

/* unixGetModuleFileName (prog, buf, bufSiz)
 * get the full path of the executable being run
 * in the process, follow symlinks and make relative paths absolute
 * returns:
 *    0 on failure
 *    strlen of the returned buf on success (result < bufSiz)
 *    bufSiz never returned
 *    result > bufSiz to signal result buffer too small:
 *       call again with bufSiz >= result
 */
static int unixGetModuleFileName(const char *prog, char *buf, const int bufSiz)
{
  char pathName[PATH_MAX];      /* may be relative or not */
  char absPathName[PATH_MAX];
  char *path = nullptr;
  char *savePtr;
  char *p, *end = nullptr, *dir;
  int rc;
  size_t len;
  struct stat statBuf;

  *buf = '\0';
  *pathName = '\0';
  /* easy case: absolute path name */
  if ('/' == prog[0]) {
    end = safecat (pathName, sizeof(pathName), pathName, prog);
    if (!end)
      return 0;
    rc = followSymLink (pathName, sizeof(pathName));
    if (rc)
      return 0;
    if ('/' == *pathName) {     /* path already absolute */
      p = pathName;
    }
    else {
      p = getAbsPath (absPathName, sizeof(absPathName), pathName);
      if ( !p)
        return 0;
    }
    len = strlen (p);
    if (len < (size_t)bufSiz) {
      (void) memcpy (buf, p, len);
      buf[len] = '\0';
    }
    else {                      /* result too long */
      len++;                    /* add one for the terminating null */
    }
    return (int) len;
  }

  /* relative path name */
  if (strchr(prog, '/')) {
    if (!getcwd (pathName, sizeof(pathName))) {
      return 0;
    }
    if ('.' == prog[0] && '/' == prog[1]) {
      end = safecat (pathName, sizeof(pathName), pathName, prog+1);
    }
    else {
      end = safecat (pathName, sizeof(pathName), pathName, "/");
      end = safecat (pathName, sizeof(pathName), end, prog);
    }
    rc = followSymLink (pathName, sizeof(pathName));
    if (rc)
      return 0;
    if ('/' == *pathName) {     /* path already absolute */
      p = pathName;
    }
    else {
      p = getAbsPath (absPathName, sizeof(absPathName), pathName);
      if (NULL == p)
        return 0;
    }
    len = strlen (p);
    if (len < (size_t)bufSiz) {
      (void) memcpy (buf, p, len);
      buf[len] = '\0';
    }
    else {                      /* result too long */
      len++;                    /* add one for the terminating null */
    }
    return (int) len;
  } /* relative path */

  /* Third Step: Scan the path */
  p = getenv ("PATH");
  if (p) {
    len = strlen (p);
    path = static_cast<char *>( malloc( len + 1 ) );
    if (!path) {
      errno = ENOMEM;
      return 0;
    }
    strcpy (path, p);
    errno = 0;
    for (dir = strtok_r (path, ":", &savePtr);
         dir;
         dir = strtok_r (nullptr, ":", &savePtr)) {
      if ('.' == dir[0] && '\0' == dir[1]) {
        if (! getcwd (pathName, sizeof(pathName))) {
          goto wefail;
        }
        end = pathName + strlen(pathName);
      }
      else {
        *pathName = '\0';
        end = safecat (pathName, sizeof(pathName), pathName, dir);
        if (!end)
          goto wefail;
      }
      if (*(end-1) != '/') { /* SSN added; this helps */
        end = safecat (pathName, sizeof(pathName), end, "/");
      }
      end = safecat (pathName, sizeof(pathName), end, prog);
      if (!end)
        goto wefail;
      if (!access (pathName, X_OK)
          && (0 == stat(pathName, &statBuf))
          && ! S_ISDIR(statBuf.st_mode)
          ) {
        rc = followSymLink (pathName, sizeof(pathName));
        if (rc)
          goto wefail;
        if ('/' == *pathName) { /* path already absolute */
          p = pathName;
        }
        else {
          p = getAbsPath (absPathName, sizeof(absPathName), pathName);
          if (!p)
            goto wefail;
        }
        len = strlen (p);
        if (len < (size_t)bufSiz) {
          (void) memcpy (buf, p, len);
          buf[len] = '\0';
        }
        else {                      /* result too long */
          len++;                    /* add one for the terminating null */
        }
        free (path);
        return (int) len;
      } /* if found in path */
    } /* end loop over dirs in path */
    free (path);
    errno = ENOENT;
    return 0;
  } /* if (path is set) */

 wefail:
  if (path) {
    free (path);
  }
  errno = ENOENT;
  return 0;
} /* unixGetModuleFileName */

static char *wrapUnixGMFN (const char *argv0, char *res, const int maxLen)
{
   constexpr bool Test_GMFN {};
   char appDir[PATH_MAX];

   if (Test_GMFN)
      printf ("argv[0] is '%s'\n", argv0);
   int len = unixGetModuleFileName( argv0, appDir, sizeof( appDir ) );
   if (0 == len) {
      if (Test_GMFN)
         printf ("wrapUnixGMFN(): Unable to get module file name of '%s'\n", argv0);
   }
   else if (len <= maxLen) {
      if (Test_GMFN)
         printf ("Module file name is '%s'\n", appDir);
   }
   else {
      if (Test_GMFN) {
         printf ("*** Error: Module file name too long:"
                 " %d chars exceeds allowed length of %d\n", len, maxLen);
         printf ("*** Module file name is '%s'\n", appDir);
      }
      len = 0;  /* just kill it, can't use it anyway */
   }

   /* Copy string of length len back to Pascal */
   for ( int i = 1;  i <= len;  i++)
      res[i] = appDir[i-1];
   res[0] = static_cast<char>( len );

   return res;
}
#endif

void initParamStr( const int argc, const char **argv )
{
   paramstr.resize( argc );
   for( int i {}; i < argc; i++ )
   {
      paramstr[i] = argv[i];
      if( !i ) // absolute executable path
      {
#if defined(_WIN32)
         // length taken from Delphi's System.pas unit
         std::array<WCHAR, MAX_PATH> bufW {}, shortNameW {};
         std::array<char, MAX_PATH> bufA {};
         auto r { GetModuleFileNameW( nullptr, bufW.data(), (DWORD)bufW.size() ) };
         if(!r)
         {
            paramstr.front().clear();
            continue;
         }
         if(r < 256 && allASCIIchars(bufW.data(), r))
            cpW2A(bufA.data(), bufW.data(), r);
         else
         {
            r = GetRobustShortPathW(bufW.data(), shortNameW.data(), 256);
            if(!r)
            {
               paramstr.front().clear();
               continue;
            }
            if(allANSIchars( shortNameW.data(), r ))
            {
               cpW2A(bufA.data(), shortNameW.data(), r);
            }
            else
            {
               // if we reach here all that is available is super-ANSI: return empty str
               paramstr.front().clear();
               continue;
            }
         }
         paramstr.front() = std::string { bufA.data(), r };
#else
         std::string buf, msg;
         utils::sstring fsbuf;
         switch( [[maybe_unused]] int rc = xGetExecName( buf, msg ) )
         {
            case 0:
               paramstr.front() = buf;
               break;
            case 1:
               paramstr.front().clear();
               continue;
            default:
               wrapUnixGMFN(argv[0], fsbuf.data(), fsbuf.size());
               paramstr.front() = fsbuf.data();
               break;
         }
#endif
      }
   }
}

#ifndef _WIN32
/* local use only: be sure to call with enough space for the snprintf */
static void myStrError( int n, char *buf, const size_t bufSiz )
{
#if defined( _WIN32 )
   if( strerror_s( buf, bufSiz, n ) )
      (void) std::snprintf( buf, bufSiz, "errno = %d", n );
#else
   if( strerror_r( n, buf, bufSiz ) )
      (void) std::snprintf( buf, bufSiz, "errno = %d", n );
#endif
}

int xGetExecName( std::string &execName, std::string &msg )
{
   int rc { 8 };
   std::array<char, 4096> execBuf {};
#if defined( __APPLE__ )
   std::array<char, 2048> tmpBuf {};
   auto pid = getpid();
   int k = proc_pidpath( pid, execBuf.data(), sizeof( char ) * execBuf.size() );
   execName.assign( execBuf.data() );
   if( k <= 0 )
   {
      myStrError( errno, tmpBuf.data(), sizeof( char ) * tmpBuf.size() );
      msg = "proc_pidpath(pid="s + IntToStr( pid ) + ") failed: "s + std::string( tmpBuf.begin(), tmpBuf.end() );
      execName.clear();
      rc = 4;
   }
   else
      rc = 0;
#elif defined( __linux )
   static_assert(execBuf.size() >= PATH_MAX);
   std::array<char, 2048> tmpBuf {};
   auto ssz = readlink( "/proc/self/exe", execBuf.data(), sizeof( char ) * execBuf.size() );
   execName.assign( execBuf.data() );
   if( ssz < 0 )
   {
      /* Some container do not mount /proc */
      const char *exec_path = (const char *)getauxval(AT_EXECFN);
      if (exec_path && realpath(exec_path, execBuf.data())) {

         execName.assign( execBuf.data() );
         ssz = execBuf.size() - 1;
         rc = 0;

      } else {

         myStrError( errno, tmpBuf.data(), tmpBuf.size() * sizeof( char ) );
         msg = "readlink(/proc/self/exe,...) failure: "s + std::string( tmpBuf.begin(), tmpBuf.end() );
         execName.clear();
         return 4;
      }
   }
   else
   {
      ssz = std::min<decltype( ssz )>( execBuf.size() - 1, ssz );
      rc = 0;
   }
#elif defined( _WIN32 )
   if( const auto k = GetModuleFileNameA( nullptr, execBuf.data(), static_cast<DWORD>( sizeof( char ) * execBuf.size() ) ); !k )
   {
      msg = "GetModuleFileName() failure: rc="s + IntToStr( k );
      execName.clear();
      rc = 4;
   }
   else
   {
      rc = 0;
      execName.assign( execBuf.data() );
   }
#else
   execName.clear();
   msg = "not implemented for this platform"s;
#endif
   return !rc && execName.length() > 255 ? 1 : rc;
}
#endif

// return:0 on success, 1 if truncated result, 2 if not lib, >2 o/w
int p3GetExecName( std::string &execName, std::string &msg )
{
   execName.clear();
#if defined( _WIN32 )
   std::array<char, 256> buf {};
   const auto rc = GetModuleFileNameA( nullptr, buf.data(), static_cast<int>( buf.size() ) );
   if( !rc )
   {
      msg = "GetModuleFileNameA call failed";
      return 3;
   }
   if( rc >= 256 )
   {
      buf.back() = '\0';
      execName.assign( buf.data() );
      msg = "result truncated to 255 chars";
      return 1;
   }
   execName.assign( buf.data() );
   msg.clear();
   return 0;
#else
   msg = "P3: not yet implemented";
   return xGetExecName( execName, msg );
#endif
}



#ifdef __IN_CPPMEX__
// Get the first MAC address as a shortstring, in form aa:bb:1f:0a:b1:22
// returns true on success, false on failure
bool p3GetFirstMACAddress( std::string &mac )
{
#if defined( __linux__ )
   {
      std::array<char, 1024> buffer {};
      int success {};

      const int sock = socket( AF_INET, SOCK_DGRAM, IPPROTO_IP );
      if( sock == -1 )
         return false;

      ifconf ifc {};
      ifc.ifc_len = buffer.size();
      ifc.ifc_buf = buffer.data();
      if( ioctl( sock, SIOCGIFCONF, &ifc ) == -1 )
         return false;

      ifreq ifr {};

      {
         ifreq *it = ifc.ifc_req;
         const ifreq *const end = it + ifc.ifc_len / sizeof( struct ifreq );

         for( ; it != end; ++it )
         {
            strcpy( ifr.ifr_name, it->ifr_name );
            if( ioctl( sock, SIOCGIFFLAGS, &ifr ) == 0 )
            {
               if( ifr.ifr_flags & IFF_LOOPBACK ) /* don't count loopback */
                  continue;
               if( ioctl( sock, SIOCGIFHWADDR, &ifr ) == 0 )
               {
                  success = 1;
                  break;
               }
            }
         } /* loop over interfaces */
      }

      if( success )
      {
         unsigned char mb[6];
         memcpy( mb, ifr.ifr_hwaddr.sa_data, 6 );
         constexpr int bufSiz{18};
         std::array<char, bufSiz> buf {};
         std::snprintf( buf.data(), sizeof(char)*bufSiz, "%02x:%02x:%02x:%02x:%02x:%02x", mb[0], mb[1], mb[2], mb[3], mb[4], mb[5] );
         mac.assign( buf.data() );
         return true;
      }

      return false;
   } /* if __linux__ */
#elif defined( __APPLE__ )
   {
      char prevName[IF_NAMESIZE];
      int mib[6];
      int sock;
      int halfDone = 0; /* true if we have a MAC number for an interface that is down */
      struct ifconf ifc {
      };
      char buf[1024];
      char buf2[1024];
      unsigned char *mp;
      struct ifreq ifr {
      };
      struct ifreq *it, *end;
      size_t recLen, sz;
      struct if_msghdr *ifm;
      struct sockaddr_dl *sdl;

      sock = socket( PF_INET, SOCK_DGRAM, IPPROTO_IP );
      if( sock < 0 ) return false;
      ifc.ifc_len = sizeof( buf );
      ifc.ifc_buf = buf;
      if( ioctl( sock, SIOCGIFCONF, &ifc ) ) return false;
      it = ifc.ifc_req;
      end = (struct ifreq *) ( (unsigned char *) ifc.ifc_buf + ifc.ifc_len );

      mib[0] = CTL_NET;
      mib[1] = AF_ROUTE;
      mib[2] = 0;
      mib[3] = AF_LINK;
      mib[3] = 0;
      mib[4] = NET_RT_IFLIST;
      prevName[0] = '\0';
      for( ; it < end; it = (struct ifreq *) ( (unsigned char *) it + recLen ) )
      {
         recLen = _SIZEOF_ADDR_IFREQ( *it );
         if( 0 == strcmp( it->ifr_name, prevName ) ) /* just checked it already */
            continue;
         (void) strcpy( prevName, it->ifr_name );
         (void) strcpy( ifr.ifr_name, it->ifr_name );
         if( ioctl( sock, SIOCGIFFLAGS, &ifr ) ) /* we should always get flags but if not skip ahead */
            continue;
         if( ifr.ifr_flags & IFF_LOOPBACK ) /* always skip loopback interfaces */
            continue;
         if( halfDone && ( 0 == ( ifr.ifr_flags & IFF_UP ) ) )
            continue; /* we already have a MAC address for a down interface */
         mib[5] = (int) if_nametoindex( it->ifr_name );
         if( 0 == mib[5] )
            continue; /* no valid index found */
         sz = sizeof( buf2 );
         if( sysctl( mib, 6, buf2, &sz, nullptr, 0 ) )
            continue; /* sysctl call failed */
         ifm = (struct if_msghdr *) buf2;
         /* printf ("msglen 0 = %d\n", ifm->ifm_msglen); */
         sdl = (struct sockaddr_dl *) ( ifm + 1 );
         if( RTM_IFINFO != ifm->ifm_type )
            continue; /* WTF */
         mp = (unsigned char *) LLADDR( sdl );
         constexpr int macBufSiz { 18 };
         char macBuf[macBufSiz];
         std::snprintf( (char *) macBuf, macBufSiz, "%02x:%02x:%02x:%02x:%02x:%02x",
                        mp[0], mp[1], mp[2], mp[3], mp[4], mp[5] );
         mac.assign( macBuf );
         if( 0 != ( ifr.ifr_flags & IFF_UP ) )
            return true;
         else
            halfDone = 1;
      } /* loop over interfaces */
      return false;
   } /* if __APPLE__ */
#elif defined( _WIN32 )
   ULONG bufSiz{4096}/*, prevBufSiz{4096}*/;
   int nTries = 0;
   constexpr int maxTries = 3;
   PIP_ADAPTER_ADDRESSES addrBuf {};
   DWORD dwrc;
   bool halfDone {}; // if we have a MAC number for an interface that is down
   do {
      constexpr ULONG flags = GAA_FLAG_INCLUDE_PREFIX;
      addrBuf = static_cast<IP_ADAPTER_ADDRESSES *>( std::malloc( bufSiz ) );
      if( !addrBuf )
         return false;
      dwrc = GetAdaptersAddresses( AF_INET, flags, nullptr, addrBuf, &bufSiz );
      if( ERROR_BUFFER_OVERFLOW == dwrc )
      {
         //prevBufSiz = bufSiz;
         std::free( addrBuf );
         addrBuf = nullptr;
      }
      nTries++;
   } while( ERROR_BUFFER_OVERFLOW == dwrc && nTries < maxTries );
   if( NO_ERROR != dwrc )
   {
      if( addrBuf )
         std::free( addrBuf );
      return false;
   }
   for( PIP_ADAPTER_ADDRESSES currAddr = addrBuf; currAddr; currAddr = currAddr->Next )
   {
      DWORD ifType = currAddr->IfType;
      if( IF_TYPE_ETHERNET_CSMACD != ifType && IF_TYPE_IEEE80211 != ifType )
         continue;
      if( halfDone && IfOperStatusUp != currAddr->OperStatus )
         continue; /* we already have a MAC address for a down interface */
      if( 6 != currAddr->PhysicalAddressLength )
         continue;
      auto *mp = static_cast<unsigned char *>( currAddr->PhysicalAddress );
      std::array<char, 18> macBuf {};
      _snprintf( static_cast<char *>( macBuf.data() ), sizeof(char)*macBuf.size(), "%02x:%02x:%02x:%02x:%02x:%02x", mp[0], mp[1], mp[2], mp[3], mp[4], mp[5] );
      mac.assign( macBuf.data() );
      if( IfOperStatusUp == currAddr->OperStatus )
      {
         std::free( addrBuf );
         return true;
      }
      halfDone = true;
      return false;
   }
   std::free( addrBuf );
   return false;
   /* if _WIN32 */
#else
   return false;
#endif
}

static void mkInvalidSock(T_P3SOCKET &s)
{
#if defined(_WIN32)
   s.wsocket = INVALID_SOCKET;
#else
   s.socketfd = -1;
#endif
}

// returns the canonical but OS-specific INVALID SOCKET
T_P3SOCKET p3SockGetInvalid()
{
   T_P3SOCKET res {};
   mkInvalidSock( res );
   return res;
}

// returns true if s is an invalid socket, false if s is valid
bool p3SockIsInvalid( T_P3SOCKET s )
{
#if defined(_WIN32)
   return s.wsocket == INVALID_SOCKET;
#else
   return s.socketfd == -1;
#endif
}

// close an open socket
// returns 0 on success, -1 on failure
int p3SockClose( T_P3SOCKET &s )
{
   int res;
#if defined( _WIN32 )
   res = closesocket( s.wsocket ) ? -1 : 0;
#else
   res = close( s.socketfd );
#endif
   mkInvalidSock( s );
   return res;
}

// create a connected socket by hitting the server on the given port
// returns the socket on success, invalid socket on failure
T_P3SOCKET p3SockCreateConnectedClient( int port )
{
   T_P3SOCKET res {};
   mkInvalidSock( res );
#if defined( _WIN32 )
   const SOCKET s { socket( AF_INET, SOCK_STREAM, 0 ) };
   if( s == INVALID_SOCKET ) return res;
   SOCKADDR_IN addr {};
   std::memset( &addr, 0, sizeof( addr ) );
   addr.sin_family = AF_INET;
   InetPtonA( AF_INET, "127.0.0.1", &addr.sin_addr );
   addr.sin_port = htons( port );
   if( connect( s, reinterpret_cast<SOCKADDR *>( &addr ), sizeof( addr ) ) == SOCKET_ERROR )
   {
      closesocket( s );
      return res;
   }
   res.wsocket = s;
   return res;
#else
   sockaddr_in servaddr {};
   const int sockfd { socket( AF_INET, SOCK_STREAM, 0 ) };
   if( -1 == sockfd ) return res;
   (void) std::memset( &servaddr, 0, sizeof( servaddr ) );
   servaddr.sin_family = AF_INET;
   servaddr.sin_addr.s_addr = htonl( INADDR_LOOPBACK );
   servaddr.sin_port = htons( port );
   if( connect( sockfd, reinterpret_cast<sockaddr *>( &servaddr ), sizeof( servaddr ) ) )
   {
      (void) close( sockfd );
      return res;
   }
   res.socketfd = sockfd;
   return res;
#endif
}

// control the nonblocking bit for the socket s
// mode=false: --> NONBLOCK bit is disabled (this is the default on socket creation)
// mode= true: --> NONBLOCK bit is enabled
// returns true if the operation succeeded, false o/w
bool p3SockSetNonBlockingMode(const T_P3SOCKET s, bool mode)
{
#if defined(_WIN32)
   auto u {mode ? 1ul : 0};
   return NO_ERROR == ioctlsocket( s.wsocket, FIONBIO, &u);
#else
   const int fd = s.socketfd;
   int flags { fcntl( fd, F_GETFL, 0 ) };
   if( flags < 0 )// error, should never happen
      return false;
   if( mode )
   {
      if( flags & O_NONBLOCK )
         return true;// already set
      flags |= O_NONBLOCK;
   }
   else
   {
      if( !( flags & O_NONBLOCK ) )
         return true;// already not set
      flags &= ~O_NONBLOCK;
   }
   return !fcntl( fd, F_SETFL, flags );
#endif
}

bool p3SockSendEx(T_P3SOCKET s, const char *buf, int count, int &res, bool pollFirst, int timeOut);

// sends the data in buf via s.  At most count bytes will be sent
// normal sockets can block on write.  Non-blocking sockets will not block
// RETURNS
//   TRUE on success: no-write-because-WOULDBLOCK, or a successful write
//   FALSE on failure: e.g. waiting interrupted by signal
// if the function returns TRUE:
//   *res >= 0: the number of bytes written
//   *res  < 0: no write was attempted because sufficient space was not available (i.e. WOULDBLOCK)
// if the function returns FALSE:
//   *res: errno or GetLastError value
bool p3SockSend( const T_P3SOCKET s, const char *buf, int count, int &res )
{
   return p3SockSendEx( s, buf, count, res, false, 0 );
}

// sends the data in buf via s.  At most count bytes will be sent
// Prior to reading the socket, we poll the socket (i.e. wait at most timeOut millisecs
// for some space to become available)
// RETURNS
//   TRUE on success: timeout with nothing available, or a successful write
//   FALSE on failure: e.g. waiting interrupted by signal
// if the function returns TRUE:
//   *res >= 0: the number of bytes written
//   *res  < 0: timeout reached while waiting - no write was attempted because a write would block
// if the function returns FALSE:
//   *res: errno or GetLastError value
bool p3SockSendTimeout( T_P3SOCKET s, const char *buf, const int count, int &res, const int timeOut )
{
   return p3SockSendEx( s, buf, count, res, true, timeOut );
}

// sends the data in buf via s.  At most count bytes will be sent
// if pollFirst is true,
//   wait/poll at most timeout milliseconds for the socket to be ready before returning
//   if timeout <= 0, wait/poll returns immediately
// else
//   do not wait/poll, but instead immediately make the (potentially blocking) recv call
// RETURNS
//   TRUE on success: timeout with no write, or no-write-because-WOULDBLOCK, or a successful write
//   FALSE on failure: e.g. waiting interrupted by signal
// if the function returns TRUE:
//   *res >= 0: the number of bytes written (not necessarily count!!)
//   *res  < 0: wait/poll called timed out, or no-write-because-WOULDBLOCK
//              nothing written because the write call would block
// if the function returns FALSE:
//   *res: errno or GetLastError value
bool p3SockSendEx(T_P3SOCKET s, const char *buf, int count, int &res, bool pollFirst, const int timeOut)
{
   // do not call it this way!!
   if(count <= 0) return true;

   int timeOutLocal = timeOut > 0 ? timeOut : 0;    // no wait / nonblocking

#if defined( _WIN32 )
   if (pollFirst) {
      pollfd fds[1];
      fds->fd = (SOCKET) s.wsocket;
      fds->events = POLLOUT;
      int rc = WSAPoll(fds, 1, timeOutLocal);
      if (rc < 0) {
         res = WSAGetLastError();
         return false;
      }
      if (0 == rc) { // indicate that we hit the timeout with no way to write
         res = -1;
         return true;
      }
      if (! (fds->revents & POLLOUT))
         return false;
   }
   int rc = send(s.wsocket, buf, count, 0);
   if (SOCKET_ERROR == rc) { // should never happen
      res = WSAGetLastError();
      if (WSAEWOULDBLOCK == res) {
         res = -1; // no space or availability to write
         return true;
      }
      return false;
   }
   res = rc;
   return true;
#else
   if (pollFirst) {
      pollfd fds[1];
      fds->fd = s.socketfd;
      fds->events = POLLOUT;
      int rc = poll(fds, 1, timeOutLocal);
      if (rc < 0) {
         res = errno;
         return false;
      }
      if (0 == rc) {  // indicate that we hit the timeout with no way to write
         res = -1;
         return true;
      }
      if (! (fds->revents & POLLOUT))
         return false;
   }
   const ssize_t ssz = send (s.socketfd, reinterpret_cast<const void *>(buf), count, 0);
   if (ssz < 0) { // should never happen
      if ((EAGAIN == errno) || (EWOULDBLOCK == errno)) {
         res = -1; // no space or availability to write
         return true;
      }
      res = errno;
      return false;
   }
   res = static_cast<int>( ssz );
   return true;
#endif
}

int p3SockStartUp()
{
#if defined(_WIN32)
   WSADATA wsa;
   return WSAStartup(MAKEWORD(2, 0), &wsa);
#else
   return 0;
#endif
}

void p3SockCleanUp()
{
#if defined( _WIN32 )
   WSACleanup();
#endif
}

// receives data via s, returning the result in buf.  At most count bytes are read
// if pollFirst is true,
//   wait/poll at most timeout milliseconds for the socket to contain data before returning
//   if timeout <= 0, wait/poll returns immediately
// else
//   do not wait/poll, but instead immediately make the (potentially blocking) recv call
// RETURNS
//   TRUE on success: timeout with no read, or no-read-because-WOULDBLOCK, or a successful read
//   FALSE on failure: e.g. waiting interrupted by signal
// if the function returns TRUE:
//   *res >= 0: the number of bytes read (zero means end-of-file or end-of-stream)
//   *res  < 0: wait/poll called timed out, or no-read-because-WOULDBLOCK
//              nothing read because nothing is available
// if the function returns FALSE:
//   *res: errno or GetLastError value
static bool p3SockRecvEx( const T_P3SOCKET s, char *buf, int count, int &res, bool pollFirst, const int timeOut )
{
   if( count <= 0 )// do not call it this way!!
      return true;

   int timeOutLocal { std::max<int>( 0, timeOut ) };// no wait / nonblocking, milliseconds
#if defined( _WIN32 )
   if( pollFirst )
   {
      pollfd fds[1];
      fds->fd = static_cast<SOCKET>( s.wsocket );
      fds->events = POLLIN;
      int rc = WSAPoll( fds, 1, timeOutLocal );
      if( rc < 0 )
      {
         res = WSAGetLastError();
         return false;
      }
      if( 0 == rc )
      {// indicate that we hit the timeout with nothing to receive
         res = -1;
         return true;
      }
      if( !( fds->revents & POLLIN ) )
         return false;
   }
   int rc = recv( (SOCKET) s.wsocket, (char *) buf, count, 0 );
   if( SOCKET_ERROR == rc )
   {// should never happen
      res = WSAGetLastError();
      if( WSAEWOULDBLOCK == res )
      {
         res = -1;// nothing is available
         return true;
      }
      return false;
   }
   res = rc;
#else
   if( pollFirst )
   {
      pollfd fds[1];
      fds->fd = s.socketfd;
      fds->events = POLLIN;
      int rc = poll( fds, 1, timeOutLocal );
      if( rc < 0 )
      {
         res = errno;
         return false;
      }
      if( 0 == rc )
      {
         // indicate that we hit the timeout with nothing to receive
         res = -1;
         return true;
      }
      if( !( fds->revents & POLLIN ) )
         return false;
   }
   const ssize_t ssz = recv( s.socketfd, reinterpret_cast<void *>( buf ), count, 0 );
   if( ssz < 0 )
   {
      if( EAGAIN == errno || EWOULDBLOCK == errno )
      {
         res = -1;// nothing is available
         return true;
      }
      res = errno;// unusual case, but possible: interrupted by signal??
      return false;
   }
   res = static_cast<int>( ssz );
#endif
   return true;
}

// receives data via s, returning the result in buf.  At most count bytes are read
// normal sockets can block on read.  Non-blocking sockets will not block
// RETURNS
//   TRUE on success: no-read-because-WOULDBLOCK, or a successful read
//   FALSE on failure: e.g. waiting interrupted by signal
// if the function returns TRUE:
//   *res >= 0: the number of bytes read (zero means end-of-file or end-of-stream)
//   *res  < 0: no read was attempted because nothing was available (i.e. WOULDBLOCK)
// if the function returns FALSE:
//   *res: errno or GetLastError value
bool p3SockRecv( const T_P3SOCKET s, char *buf, const int count, int &res )
{
   return p3SockRecvEx( s, buf, count, res, false, 0 );
}

// receives data via s, returning the result in buf.  At most count bytes are read
// Prior to reading the socket, we poll the socket (i.e. wait at most timeOut millisecs
// for some data to arrive that we can read)
// RETURNS
//   TRUE on success: timeout with nothing available, or a successful read
//   FALSE on failure: e.g. waiting interrupted by signal
// if the function returns TRUE:
//   *res >= 0: the number of bytes read (zero means end-of-file or end-of-stream)
//   *res  < 0: timout reached - no read was attempted because nothing is available
// if the function returns FALSE:
//   *res: errno or GetLastError value
bool p3SockRecvTimeout( const T_P3SOCKET s, char *buf, const int count, int &res, const int timeOut )
{
   return p3SockRecvEx( s, buf, count, res, true, timeOut );
}

// wait for / accept a client connection to the server socket
// returns the connected socket on success, invalid sockwet on failure
// timeOut = 0 means no timeout, otherwise it is the timeout in milliseconds
T_P3SOCKET p3SockAcceptClientConn( T_P3SOCKET srvSock, const uint32_t timeOut )
{
   T_P3SOCKET res {};
   mkInvalidSock( res );
#if defined(_WIN32)
   const auto &listenSock {srvSock.wsocket};
   constexpr int selectSock {0};
#else
   const auto &listenSock {srvSock.socketfd};
   const int selectSock {listenSock+1};
#endif
   if( timeOut )
   {
      fd_set readfds;
      FD_ZERO( &readfds );
      FD_SET( listenSock, &readfds );
      timeval timeout {};
      timeout.tv_sec = static_cast<long>( timeOut / 1000 );
      timeout.tv_usec = static_cast<long>( timeOut % 1000 * 1000 );
      if( const int rc { select( selectSock, &readfds, nullptr, nullptr, &timeout ) };
          rc <= 0 || !FD_ISSET( listenSock, &readfds ) )
         return res;// invalid sock
   }
#if defined( _WIN32 )
   res.wsocket = accept( srvSock.wsocket, nullptr, nullptr );
#else
   sockaddr_in cli {};
   // Accept the client connection request
   socklen_t len { sizeof( cli ) };
   const int connfd {accept(srvSock.socketfd, reinterpret_cast<sockaddr *>( &cli ), &len)};
   if(connfd < 0)
      return res;// invalid sock
   assert(len <= sizeof(cli));
   res.socketfd = connfd;
#endif
   return res;
}

// create a server socket listening on localhost
// returns the socket on success, invalid socket on failure
T_P3SOCKET p3SockCreateServerSocket( int port, int *retCode )
{
   if(retCode)
      *retCode = 0;
   T_P3SOCKET res {};
   mkInvalidSock( res );
#if defined( _WIN32 )
   const auto acceptSocket { socket( AF_INET, SOCK_STREAM, IPPROTO_TCP ) };
   if( INVALID_SOCKET == acceptSocket )
      return res;
   SOCKADDR_IN addr;
   (void) std::memset( &addr, 0, sizeof( addr ) );
   addr.sin_family = AF_INET;
   // Use inet_pton() or InetPton() instead or define _WINSOCK_DEPRECATED_NO_WARNINGS to disable deprecated API warnings
   addr.sin_addr.s_addr = inet_addr( "127.0.0.1" );
   //InetPtonA( AF_INET, "127.0.0.1", &addr );
   addr.sin_port = htons( port );
   int rc { bind( acceptSocket, reinterpret_cast<SOCKADDR *>( &addr ), sizeof( addr ) ) };
   if( rc == SOCKET_ERROR )
   {
      if( retCode )
         *retCode = WSAGetLastError();
      closesocket( acceptSocket );
      return res;
   }
   rc = listen( acceptSocket, 5 );
   if( rc == SOCKET_ERROR )
   {
      if( retCode )
         *retCode = WSAGetLastError();
      closesocket( acceptSocket );
      return res;
   }
   res.wsocket = acceptSocket;
#else
   sockaddr_in servaddr {};
   const int sockfd { socket( AF_INET, SOCK_STREAM, 0 ) };
   if( sockfd == -1 ) return res;
   (void) std::memset( &servaddr, 0, sizeof( servaddr ) );
   // assign IP, PORT
   servaddr.sin_family = AF_INET;
   servaddr.sin_addr.s_addr = htonl( INADDR_LOOPBACK );
   servaddr.sin_port = htons( port );

   if( bind( sockfd, reinterpret_cast<sockaddr *>( &servaddr ), sizeof( servaddr ) ) )
   {
      if(retCode)
         *retCode = errno;
      (void) close( sockfd );
      return res;
   }
   if( listen( sockfd, 5 ) )
   {
      if(retCode)
         *retCode = errno;
      (void) close( sockfd );
      return res;
   }
   res.socketfd = sockfd;
#endif
   return res;
}

// determine port assigned to socket from OS
// useful in case bind was called with port=0
// RETURNS
//   port number on success.
//   -1 on failure: e.g. incorrect inputs or networking subsystem not initialized.
// if the function returns a port number >=0 res is not set.
// if the function returns -1:
//   *res: errno or WSAGetLastError value
int p3SockGetPort( T_P3SOCKET s, int &res )
{
   int result{-1};
   sockaddr_in addr {};
   int rc;
#if defined(_WIN32)
   int addrLen = sizeof(sockaddr_in);
   rc = getsockname(s.wsocket, (SOCKADDR*)&addr, &addrLen);
   if(rc)
   {
      res = WSAGetLastError();
      return -1;
   }
#else
   socklen_t addrLen = sizeof(sockaddr_in);
   rc = getsockname(s.socketfd, reinterpret_cast<sockaddr *>( &addr ), &addrLen);
   if(rc)
   {
      res = errno;
      return -1;
   }
#endif
   result = ntohs(addr.sin_port);
   return result;
}
#endif // __IN_CPPMEX__

int p3SomeIOResult()
{
#if defined(_WIN32)
   return ERROR_OPEN_FAILED;
#else
   return 0;
#endif
}

}// namespace rtl::p3utils
