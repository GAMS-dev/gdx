cmake_minimum_required(VERSION 3.16)
project(gdx)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_OSX_DEPLOYMENT_TARGET 14.4)

# Set cmake modules directory (i.e. the one which contains all user-defined FindXXX.cmake files among other things)
set(CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)

option(GDX_THREAD_SAFE "Build thread-safe version of GDX" OFF)
option(NO_EXAMPLES "Skip building example programs/executables" OFF)
option(NO_TESTS "Skip building unit tests" OFF)
option(NO_TOOLS "Skip building GDX tools" OFF)

include(codecov-profile)

# ccache and sccache
if(NOT DEFINED CMAKE_C_COMPILER_LAUNCHER AND NOT DEFINED CMAKE_CXX_COMPILER_LAUNCHER)
	find_program(CCACHE_FOUND ccache)
	find_program(SCCACHE_FOUND sccache)
	if (SCCACHE_FOUND) # using sccache on Windows for MSVC cl.exe compatibility!
		message("-- Found sccache at: ${SCCACHE_FOUND}")
		set(CMAKE_C_COMPILER_LAUNCHER ${SCCACHE_FOUND})
		set(CMAKE_CXX_COMPILER_LAUNCHER ${SCCACHE_FOUND})
		if(CMAKE_BUILD_TYPE STREQUAL "Debug")
			string(REPLACE "/Zi" "/Z7" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
			string(REPLACE "/Zi" "/Z7" CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG}")
		elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
			string(REPLACE "/Zi" "/Z7" CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
			string(REPLACE "/Zi" "/Z7" CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE}")
		elseif(CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
			string(REPLACE "/Zi" "/Z7" CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO}")
			string(REPLACE "/Zi" "/Z7" CMAKE_C_FLAGS_RELWITHDEBINFO "${CMAKE_C_FLAGS_RELWITHDEBINFO}")
		endif()
	elseif(CCACHE_FOUND)
		message("-- Found ccache at: ${CCACHE_FOUND}")
		set(CMAKE_C_COMPILER_LAUNCHER ${CCACHE_FOUND})
		set(CMAKE_CXX_COMPILER_LAUNCHER ${CCACHE_FOUND})
	endif()
endif()

#set(CMAKE_VERBOSE_MAKEFILE ON)
set(CMAKE_SKIP_RPATH FALSE)
set(CMAKE_SKIP_BUILD_RPATH FALSE)

if ((APPLE OR CMAKE_C_COMPILER_ID STREQUAL "Clang") AND CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL 14)
	set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-deprecated-non-prototype")
endif ()

# Injecting the SDK headers via -isystem results in build failures (of dtoaLoc.c) when using homebrew GCC
if(APPLE AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
  # 1. Fetch the active SDK path
  execute_process(
    COMMAND xcrun --show-sdk-path
    OUTPUT_VARIABLE APPLE_SDK_PATH
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )

  # 2. Add both the full SDK path and standard paths to implicit exclusions
  list(APPEND CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES
    "${APPLE_SDK_PATH}/usr/include"
    "/usr/include"
  )
  list(APPEND CMAKE_C_IMPLICIT_INCLUDE_DIRECTORIES
    "${APPLE_SDK_PATH}/usr/include"
    "/usr/include"
  )
endif()

if (APPLE)
	set(CMAKE_BUILD_RPATH @executable_path/.)
else ()
	set(CMAKE_BUILD_RPATH $ORIGIN)
endif (APPLE)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -DGC_NO_MUTEX")

add_compile_definitions(GDX_NS=gdxlib::)

if (GDX_THREAD_SAFE)
   add_compile_definitions(P3_THREAD_SAFE)
endif()

# Windows
if (CMAKE_SYSTEM_NAME MATCHES "Windows" AND NOT CYGWIN)
   add_compile_definitions(_CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
else()
   set(mylibs ${CMAKE_DL_LIBS} pthread m)
endif()

if (MSVC OR CMAKE_GENERATOR_TOOLSET STREQUAL "ClangCL")

   if("x${CMAKE_C_COMPILER_FRONTEND_VARIANT}" STREQUAL "xMSVC")
      add_compile_options(/Zc:__cplusplus /W3 /wd4267 /wd4996 /wd5105)
      if (NOT CMAKE_C_COMPILER_ID MATCHES "Clang" AND NOT CMAKE_C_COMPILER_ID MATCHES "IntelLLVM")
         add_compile_options(/Zc:preprocessor)
      endif()
      set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /EHs")
   endif()

   if (CMAKE_CXX_COMPILER_ID STREQUAL "IntelLLVM")
      # use strict floating point mode and not fast, as some 0.0 become eps in GDX files in fast mode for Intel clang
      set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /fp:precise -Wno-microsoft-include")
   endif ()
   if (CMAKE_C_COMPILER_ID STREQUAL "Clang")
      set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-unused-function -Wno-unused-but-set-variable -Wno-unused-variable")
   endif ()
endif ()

# FIXME: do we still want this? Isn't it safer to always vendor zlib?
find_package(ZLIB QUIET)
if(ZLIB_FOUND)
   message(STATUS "zlib found on system: ${ZLIB_LIBRARIES}")
   set(zlib-units "")
   set(mylibs ${mylibs} ZLIB::ZLIB)
else()
   message(STATUS "zlib not found on system. Falling back to local sources.")
   set(zlib-units
      # ZLIB modules
      # missing? run in project root: git clone https://github.com/madler/zlib zlib
      zlib/adler32.c zlib/compress.c zlib/crc32.c zlib/deflate.c zlib/gzclose.c zlib/gzlib.c zlib/gzread.c
      zlib/gzwrite.c zlib/infback.c zlib/inffast.c zlib/inflate.c zlib/inftrees.c zlib/trees.c zlib/uncompr.c
      zlib/zutil.c
   )

   # From zlib1/CMakeLists.txt
   include(CheckIncludeFile)
   include(CheckFunctionExists)
   # Check for stdarg.h
   check_include_file(stdarg.h HAVE_STDARG_H)
   # Check for unistd.h
   check_include_file(unistd.h HAVE_UNISTD_H)
   # Check for fseeko
   check_function_exists(fseeko HAVE_FSEEKO)

   # These are needed since we include "zconf.h" throught src/gdlib/gmsstrm.hpp
   add_compile_definitions(
      HAVE_UNISTD_H=$<BOOL:${HAVE_UNISTD_H}>
      HAVE_STDARG_H=$<BOOL:${HAVE_STDARG_H}>
   )

   if (NOT HAVE_FSEEKO)
      set_source_files_properties(${zlib-units} PROPERTIES COMPILE_DEFINITIONS NO_FSEEKO)
   endif()
endif()

if (UNIX)
   # -fsanitize=undefined -fno-inline
   set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wreturn-type -Wmissing-declarations -Wno-unknown-pragmas -pedantic -Wextra -Wno-unused-parameter -Wno-deprecated-copy")
   #set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}  -Wconversion -funsigned-char") # aggressive signage warnings
   if (NOT APPLE AND NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
      set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wformat-truncation=0")
   endif ()
   set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-cast-function-type")
   # strictly handle alignment and structure padding around flexible arrays (only newer compilers)
   if ((CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 16) OR
   (CMAKE_CXX_COMPILER_ID MATCHES "GCC" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 13))
      set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fstrict-flex-arrays=3")
   endif ()
   # ADD common hardening features on Linux
   if (CMAKE_SYSTEM_NAME MATCHES "Linux")
      if (NOT (CMAKE_BUILD_TYPE STREQUAL "Debug" OR CMAKE_BUILD_TYPE MATCHES "[AM]san" OR
               CMAKE_BUILD_TYPE STREQUAL "Codecov"))
         MESSAGE(STATUS "Adding fortify flags")
         set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3 ")
         set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3 ")
      endif()
      add_link_options(LINKER:-z,defs LINKER:-z,now LINKER:-z,relro LINKER:-z,noexecstack)
   endif ()
endif (UNIX)

set(gdx-core
	# P3 runtime library
	src/rtl/dtoaLoc.h
	src/rtl/dtoaLoc.c
	src/rtl/p3io.hpp
	src/rtl/p3io.cpp
	src/rtl/p3utils.hpp
	src/rtl/p3utils.cpp
	src/rtl/sysutils_p3.hpp
	src/rtl/sysutils_p3.cpp
	src/rtl/system_p3.hpp
	src/rtl/system_p3.cpp
	src/rtl/p3platform.hpp
	src/rtl/math_p3.hpp
	src/rtl/math_p3.cpp

	# gdlib essential units
	src/gdlib/gmsstrm.cpp
	src/gdlib/gmsstrm.hpp
	src/gdlib/utils.hpp
	src/gdlib/utils.cpp
	src/gdlib/strutilx.hpp
	src/gdlib/strutilx.cpp
	src/gdlib/strindexbuf.hpp

	# GDX specific units
	src/gxfile.hpp
	src/gxfile.cpp
	src/gdx.hpp

	${zlib-units}
)

set(test-deps
	src/gdlib/gmsobj.hpp
	src/gdlib/gmsobj.cpp
)

set(tests
	src/tests/doctestmain.cpp

	src/tests/gdxtests.hpp
	src/tests/gdxtests.cpp
	src/tests/gxfiletests.cpp
	src/tests/docexamplestests.cpp

	src/tests/gdlib/gmsdatatests.cpp
	src/tests/gdlib/gmsobjtests.cpp
	src/tests/gdlib/gmsstrmtests.cpp
	src/tests/gdlib/strhashtests.cpp
	src/tests/gdlib/strutilxtests.cpp
	src/tests/gdlib/utilstests.cpp
	src/tests/gdlib/strindexbuftests.cpp

	src/tests/rtl/mathp3tests.cpp
	src/tests/rtl/p3iotests.cpp
	src/tests/rtl/p3utilstests.cpp
	src/tests/rtl/sysutilsp3tests.cpp
)

set(inc-dirs
	${CMAKE_SOURCE_DIR}/zlib
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/generated
	${CMAKE_SOURCE_DIR}/src/gdlib
	${CMAKE_SOURCE_DIR}/src/global
	${CMAKE_SOURCE_DIR}/src/rtl
)

include(targets.cmake)
