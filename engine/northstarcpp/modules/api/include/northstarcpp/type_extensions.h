////////////////////////////////////////////////////////////////////////////
//	Created 	: 29.08.2008
//	Author		: Kayla Verner
// NorthStarCpp project: 2026 Kayla's Systems — Kayla Verner
////////////////////////////////////////////////////////////////////////////

#ifndef NORTHSTARCPP_TYPE_EXTENSIONS_H_INCLUDED
#define NORTHSTARCPP_TYPE_EXTENSIONS_H_INCLUDED

#include <northstarcpp/core/types.hpp>

// Legacy aliases are projections of the single canonical scalar vocabulary.
using s8 = northstarcpp::core::i8;
using u8 = northstarcpp::core::u8;
using s16 = northstarcpp::core::i16;
using u16 = northstarcpp::core::u16;
using s32 = northstarcpp::core::i32;
using u32 = northstarcpp::core::u32;
using s64 = northstarcpp::core::i64;
using u64 = northstarcpp::core::u64;

#if NORTHSTARCPP_PLATFORM_PS3
	// since stlport defines macro std, it doesn't compile if we don't include
	// any file with std namespace before we start using std namespace
#	ifdef __SNC__
#		include <assert.h>
#	endif // #ifdef __SNC__

	namespace std {
		typedef u8				uint8_t;
		typedef s8				int8_t;

		typedef u16				uint16_t;
		typedef s16				int16_t;

		typedef u32				uint32_t;
		typedef s32				int32_t;

		typedef u64				uint64_t;
		typedef s64				int64_t;

		typedef s64				_Longlong;
		typedef u64				_ULonglong;
	} // namespace std
#endif // #if NORTHSTARCPP_PLATFORM_PS3

using f32 = northstarcpp::core::f32;
using f64 = northstarcpp::core::f64;

typedef char*					pstr;
typedef char const*				pcstr;

typedef unsigned char*			pbyte;
typedef unsigned char const*	pcbyte;

typedef void*					pvoid;
typedef void const*				pcvoid;

typedef	char					string16	[16];
typedef	char					string32	[32];
typedef	char					string64	[64];
typedef	char					string128	[128];
typedef	char					string256	[256];
typedef	char					string512	[512];
typedef	char					string1024	[1024];
typedef	char					string2048	[2048];
typedef	char					string4096	[4096];

typedef	char					string_path	[260];

namespace northstarcpp {
	template <int Left, int Right>
	struct max {
		enum { value = Left >= Right ? Left : Right };
	};

	template <int Left, int Right>
	struct min {
		enum { value = Left <= Right ? Left : Right };
	};
} // namespace northstarcpp

#include <northstarcpp/type_enum_flags.h>

#endif // #ifndef NORTHSTARCPP_TYPE_EXTENSIONS_H_INCLUDED