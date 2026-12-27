#if defined(__clang__)
#define CLANG 1
#else
#define CLANG 0
#endif

#if defined(__GNUC__)&&!defined(__clang__)
#define GCC 1
#else
#define GCC 0
#endif

#if defined(_MSC_VER)&&!defined(__clang__)
#define MSVC 1
#else
#define MSVC 0
#endif

#if defined(_MSC_VER)&&defined(__clang__)
#define CLANG_CL 1
#else
#define CLANG_CL 0
#endif

static_assert(CLANG + GCC + MSVC == 1);

#if CLANG || GCC
#define Inline __attribute__((always_inline)) inline
#else
#define Inline __forceinline
#endif

#if MSVC || CLANG_CL
#if _WIN32 || _WIN64
#if _WIN64
#define BITNESS 64
#else
#define BITNESS 32
#endif
#endif
#else
#if __x86_64__ || __ppc64__
#define BITNESS 64
#else
#define BITNESS 32
#endif
#endif

#if MSVC
#define UNREACHABLE __assume(false)
#else
#define UNREACHABLE __builtin_unreachable()
#endif

#if CLANG || GCC
#define FUNCTION_NAME __PRETTY_FUNCTION__
#else
#define FUNCTION_NAME __FUNCSIG__
#endif

#define FWD(x) static_cast<decltype(x)&&>(x)
#define MOV(x) static_cast<typename std::remove_reference<decltype(x)>::type &&>(x)

#include <cstdint>
#include <utility>
#include <type_traits>
#include <array>
#include <string_view>
#include <limits>
#include <cstdlib>
#include <intrin.h>//__readgsqword
#include <bit>
#ifdef min
#undef min
#endif

#ifdef max
#undef max
#endif

using i8 = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

using usize = std::size_t;
using isize = std::intptr_t;

template<class T, usize Size>concept $Size = sizeof(T) == Size;

template<class T, usize N>
struct FixedString
{
private:
	template<usize...I>
	Inline constexpr FixedString(const T(&str)[N + 1], std::index_sequence<I...>)noexcept :m_data{ str[I]... } {}
public:
	Inline constexpr FixedString(const T(&str)[N + 1])noexcept : FixedString{ str, std::make_index_sequence<N>{} } {}

	Inline constexpr static usize size()noexcept { return N; }
	Inline constexpr const T& operator[](usize index)const noexcept { return m_data[index]; }constexpr T& operator[](usize index) noexcept { return m_data[index]; }
	Inline constexpr const T* begin()const noexcept { return m_data; }
	Inline constexpr const T* end()const noexcept { return m_data + size(); }
	Inline constexpr const T* data()const noexcept { return begin(); }
	using char_type = T;
	T m_data[N];
};

template<class T>
struct FixedString<T, 0>
{
	Inline constexpr FixedString(const T(&)[1])noexcept {}
	Inline constexpr static usize size()noexcept { return 0; }
	using char_type = T;
};

template<class T, usize N>
Inline constexpr bool operator==(const FixedString<T, N>& lhs, const FixedString<T, N>& rhs)noexcept
{
	return[&]<auto...I>(std::index_sequence<I...>)
	{
		return ((lhs[I] == rhs[I]) && ...);
	}(std::make_index_sequence<N>{});
}

template<class Char, usize N>
FixedString(const Char(&)[N]) -> FixedString<Char, N - 1>;

template<class T>concept $Int = std::is_integral<T>::value;
template<class T>concept $UInt = std::is_integral<T>::value && std::is_unsigned<T>::value;
template<class T>concept $SInt = std::is_integral<T>::value && std::is_signed<T>::value;

namespace Bits
{
	template<$UInt T>
	Inline constexpr T rotL(T l, u8 r)noexcept
	{
#if GCC
		return std::rotl(l, r);
#elif CLANG
		if constexpr (sizeof(T) == 1)return __builtin_rotateleft8(l, r);
		if constexpr (sizeof(T) == 2)return __builtin_rotateleft16(l, r);
		if constexpr (sizeof(T) == 4)return __builtin_rotateleft32(l, r);
		if constexpr (sizeof(T) == 8)return __builtin_rotateleft64(l, r);
#elif MSVC
		if (std::is_constant_evaluated())
			return std::rotl(l, r);
		else
		{
			if constexpr (sizeof(T) == 1)return _rotl8(l, r);
			if constexpr (sizeof(T) == 2)return _rotl16(l, r);
			if constexpr (sizeof(T) == 4)return _rotl(l, r);
			if constexpr (sizeof(T) == 8)return _rotl64(l, r);
		}
#endif
	}

	template<$UInt T>
	Inline constexpr T rotR(T l, u8 r)noexcept
	{
#if GCC
		return std::rotr(l, r);
#elif CLANG
		if constexpr (sizeof(T) == 1)return __builtin_rotateright8(l, r);
		if constexpr (sizeof(T) == 2)return __builtin_rotateright16(l, r);
		if constexpr (sizeof(T) == 4)return __builtin_rotateright32(l, r);
		if constexpr (sizeof(T) == 8)return __builtin_rotateright64(l, r);
#elif MSVC
		if (std::is_constant_evaluated())
			return std::rotr(l, r);
		else
		{
			if constexpr (sizeof(T) == 1)return _rotr8(l, r);
			if constexpr (sizeof(T) == 2)return _rotr16(l, r);
			if constexpr (sizeof(T) == 4)return _rotr(l, r);
			if constexpr (sizeof(T) == 8)return _rotr64(l, r);
		}
#endif
	}
}

namespace Bytes
{
	template<$UInt T>
	Inline constexpr T reverse(T x)noexcept
	{
		if constexpr (sizeof(T) == 1)
			return x;
		else if (std::is_constant_evaluated())
		{
			if constexpr (sizeof(T) == 2)
				return ((x & T(0xff)) << 8) | ((x & T(0xff00)) >> 8);
			else if constexpr (sizeof(T) == 4)
				return ((x & T(0xff)) << 24) | ((x & T(0xff00)) << 8) | ((x & T(0xff0000)) >> 8) | ((x & T(0xff000000)) >> 24);
			else if constexpr (sizeof(T) == 8)
				return ((x & T(0xff)) << 56) | ((x & T(0xff00)) << 40) | ((x & T(0xff0000)) << 24) | ((x & T(0xff000000)) << 8) | ((x & T(0xff00000000)) >> 8) | ((x & T(0xff0000000000)) >> 24) | ((x & T(0xff000000000000)) >> 40) | ((x & T(0xff00000000000000)) >> 56);
		}
		else
		{
#if CLANG || GCC
			if constexpr (sizeof(T) == 2)		return static_cast<T>(__builtin_bswap16(x));
			else if constexpr (sizeof(T) == 4)	return static_cast<T>(__builtin_bswap32(x));
			else if constexpr (sizeof(T) == 8)	return static_cast<T>(__builtin_bswap64(x));
#else
			if constexpr (sizeof(T) == 2)		return static_cast<T>(_byteswap_ushort(x));
			else if constexpr (sizeof(T) == 4)	return static_cast<T>(_byteswap_ulong(x));
			else if constexpr (sizeof(T) == 8)	return static_cast<T>(_byteswap_uint64(x));
#endif
		}
	}
}

struct Xoshiro256
{
private:
	u64 s[4];

	static constexpr u64 splitmix64(u64& x)noexcept
	{
		u64 z{ x += 0x9e3779b97f4a7c15uLL };
		z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9uLL;
		z = (z ^ (z >> 27)) * 0x94d049bb133111ebuLL;
		return z ^ (z >> 31);
	}

public:
	using result_type = u64;

	constexpr Xoshiro256(u64 initialSeed = 0) noexcept { seed(initialSeed); }

	constexpr void seed(u64 v)noexcept
	{
		s[0] = splitmix64(v);
		s[1] = splitmix64(v);
		s[2] = splitmix64(v);
		s[3] = splitmix64(v);
	}

	static constexpr u64 min() noexcept { return 0; }
	static constexpr u64 max() noexcept { return std::numeric_limits<u64>::max(); }

	constexpr u64 operator()() noexcept
	{
		const u64 result{ Bits::rotL(s[1] * 5, 7) * 9 };
		u64 t{ s[1] << 17 };
		s[2] ^= s[0];
		s[3] ^= s[1];
		s[1] ^= s[2];
		s[0] ^= s[3];
		s[2] ^= t;
		s[3] = Bits::rotL(s[3], 45);
		return result;
	}
};

//Max: Inclusive
template<$UInt T>
struct UniformUintDistribution
{
private:
	T m_max;
public:
	constexpr UniformUintDistribution(T max)noexcept :m_max{ max } {}
	template<class Generator>
	constexpr T operator()(Generator&& generator)const noexcept
	{
		using generator_result_t = typename std::remove_cvref_t<Generator>::result_type;
		static_assert(sizeof(generator_result_t) >= sizeof(T));
		static_assert(std::remove_cvref_t<Generator>::min() == 0);
		if (m_max == 0)
			return 0;
		else
		{
			generator_result_t v{ FWD(generator)() };
			if (m_max == std::numeric_limits<generator_result_t>::max())
				return static_cast<T>(v);
			else
			{
				const generator_result_t distance{ generator_result_t{m_max} + 1 };
				const generator_result_t discardThreshold{ std::remove_cvref_t<Generator>::max() / distance * distance };
				while (v >= discardThreshold)
					v = FWD(generator)();
				return static_cast<T>(v % distance);
			}
		}
	}
};
template<auto Value>constexpr auto constant{ Value };
namespace details
{
	template<class T>struct is_std_array : std::false_type {};
	template<class T, usize N>struct is_std_array<std::array<T, N>> : std::true_type {};
	template<class T>constexpr bool is_std_array_v{ is_std_array<T>::value };
}
template<class T>concept $FixSized = requires
{
	usize{ constant<std::remove_cvref_t<T>::size()> };
} || std::is_array_v<std::remove_cvref_t<T>> || details::is_std_array_v<std::remove_cvref_t<T>>;

template<class T>
	requires($FixSized<T>)
constexpr usize static_size {
	[]
		{
			if constexpr (std::is_array_v<std::remove_cvref_t<T>>)
				return sizeof(T) / sizeof(decltype(std::declval<T>()[0]));
			else
				return std::remove_cvref_t<T>{}.size();
		}()
};
template<u64 MaxValue>struct compact;
template<u64 MaxValue>using Compact = typename compact<MaxValue>::type;
template<u64 MaxValue>requires((MaxValue > 0) && MaxValue <= u8(-1)) struct compact<MaxValue> { using type = u8; };
template<u64 MaxValue>requires((MaxValue > u8(-1)) && MaxValue <= u16(-1))	struct compact<MaxValue> { using type = u16; };
template<u64 MaxValue>requires((MaxValue > u16(-1)) && MaxValue <= u32(-1))	struct compact<MaxValue> { using type = u32; };
template<u64 MaxValue>requires((MaxValue > u32(-1)) && MaxValue <= u64(-1))	struct compact<MaxValue> { using type = u64; };
namespace Algorithm
{
	template<class Generator, $FixSized Container>
	Inline constexpr void random_shuffle(Generator&& generator, Container&& container)noexcept
	{
		constexpr usize size{ static_size<Container> };
		using index_t = Compact<size>;
		if constexpr (size != 0)
			for (index_t i{ size - 1 }; i > 0; --i)
				std::swap(container[i], container[UniformUintDistribution<index_t>{i}(FWD(generator))]);
	}
}

template<u64 initial, auto...action>
struct Hasher
{
	template<$Size<1> T>
	Inline static constexpr u64 hash(const T* pInput, const T* pEnd) noexcept
	{
		u64 result{ initial };
		for (; pInput != pEnd; ++pInput)
			(action(result, static_cast<u8>(*pInput)), ...);
		return result;
	}

	Inline static constexpr u64 hash(std::string_view str)noexcept
	{
		return hash(str.data(), str.data() + str.size());
	}
};

Inline constexpr void hash_action_addition(u64& result, u8 x)noexcept { result += x; }
Inline constexpr void hash_action_multiplication_by_odd(u64& result, u8 x)noexcept { result *= (x * 2 + 1); }
Inline constexpr void hash_action_xor(u64& result, u8 x)noexcept { result ^= x; }
Inline constexpr void hash_action_rotl(u64& result, u8 x)noexcept { result = Bits::rotL(result, x); }
Inline constexpr void hash_action_rotr(u64& result, u8 x)noexcept { result = Bits::rotR(result, x); }
template<u64 X>Inline constexpr void hash_action_addition_by_constant(u64& result, u8)noexcept { result += X; }
template<u64 X>Inline constexpr void hash_action_multiplication_by_odd_constant(u64& result, u8)noexcept { result *= (X | 1); }
template<u64 X>Inline constexpr void hash_action_xor_by_constant(u64& result, u8)noexcept { result ^= X; }
template<u64 X>Inline constexpr void hash_action_bswap(u64& result, u8)noexcept { result = Bytes::reverse(result); }
template<u64 X>Inline constexpr void hash_action_rotl_by_constant(u64& result, u8)noexcept { result = Bits::rotL(result, static_cast<u8>(X)); }
template<u64 X>Inline constexpr void hash_action_rotr_by_constant(u64& result, u8)noexcept { result = Bits::rotR(result, static_cast<u8>(X)); }
template<u64 X>Inline constexpr void hash_action_xor_shift_by_constant(u64& result, u8)noexcept //https://stackoverflow.com/a/70688733
{
	constexpr u64 k{ X % (sizeof(u64) * 8 - 1) + 1 };
	static_assert(k != 0 && k < sizeof(u64) * 8);
	result = result ^ (result << k);
}

static constexpr u64 hash_action_count{ 12 };

template<auto type, u64 X>
Inline consteval auto get_hash_action()noexcept
{
	/* */if constexpr (type == 0)return hash_action_addition;
	else if constexpr (type == 1)return hash_action_multiplication_by_odd;
	else if constexpr (type == 2)return hash_action_xor;
	else if constexpr (type == 3)return hash_action_rotl;
	else if constexpr (type == 4)return hash_action_rotr;
	else if constexpr (type == 5)return hash_action_addition_by_constant<X>;
	else if constexpr (type == 6)return hash_action_multiplication_by_odd_constant<X>;
	else if constexpr (type == 7)return hash_action_xor_by_constant<X>;
	else if constexpr (type == 8)return hash_action_bswap<X>;
	else if constexpr (type == 9)return hash_action_rotl_by_constant<X>;
	else if constexpr (type == 10)return hash_action_rotr_by_constant<X>;
	else if constexpr (type == 11)return hash_action_xor_shift_by_constant<X>;
}

template<u64 length>
struct HasherData
{
	u64 initial{};
	std::array<u64, length> types{};
	std::array<u64, length> values{};

	consteval HasherData(u64 seed)noexcept
	{
		Xoshiro256 rng{ seed };
		initial = rng();
		for (u64 i{}; i != length; ++i)
			types[i] = i % hash_action_count;
		Algorithm::random_shuffle(rng, types);
		for (u64& value : values)
			value = rng();
	}
};

template<u64 seed, u64 length, auto...I>
constexpr auto generate_hasher(std::integer_sequence<u64, I...>)noexcept
{
	static constexpr HasherData<length> data{ seed };
	return Hasher
		<
		data.initial,
		get_hash_action<data.types[I], data.values[I]>()...
		>{};
}

template<u64 seed, u64 length>
using random_hasher = decltype(generate_hasher<seed, length>(std::make_integer_sequence<u64, length>{}));

template <$UInt T, T FnvPrime, T OffsetBasis, bool A>
struct FNV
{
	static constexpr T hash(std::string_view input) noexcept
	{
		T result{ OffsetBasis };
		for (const auto c : input)
		{
			if constexpr (A)
			{
				result ^= c;
				result *= FnvPrime;
			}
			else
			{
				result *= FnvPrime;
				result ^= c;
			}
		}
		return result;
	}
};
using Fnv32 = FNV<u32, 16777619, 2166136261, false>;
using Fnv32a = FNV<u32, 16777619, 2166136261, true>;
using Fnv64 = FNV<u64, 1099511628211ULL, 14695981039346656037ULL, false>;
using Fnv64a = FNV<u64, 1099511628211ULL, 14695981039346656037ULL, true>;

namespace Windows
{
	enum class ImageSubsystem :u16
	{
		unknown = 0,//Unknown subsystem.
		native = 1,//Image doesn't require a subsystem.
		windows_gui = 2,//Image runs in the Windows GUI subsystem.
		windows_cui = 3,//Image runs in the Windows character subsystem.
		os2_cui = 5,//image runs in the OS/2 character subsystem.
		posix_cui = 7,//image runs in the Posix character subsystem.
		native_windows = 8,//image is a native Win9x driver.
		windows_ce_gui = 9,//Image runs in the Windows CE subsystem.
		efi_application = 10,
		efi_boot_service_driver = 11,
		efi_runtime_driver = 12,
		efi_rom = 13,
		xbox = 14,
		windows_boot_application = 16,
		xbox_code_catalog = 17
	};

	enum class ImageDllCharacteristicsFlag :u16
	{
		high_entropy_va = 0x0020,	  // Image can handle a high entropy 64-bit virtual address space.
		dynamic_base = 0x0040,     // DLL can move.
		force_integrity = 0x0080,     // Code Integrity Image
		nx_compat = 0x0100,     // Image is NX compatible
		no_isolation = 0x0200,     // Image understands isolation and doesn't want it
		no_seh = 0x0400,     // Image does not use SEH.  No SE handler may reside in this image
		no_bind = 0x0800,     // Do not bind this image.
		appcontainer = 0x1000,     // Image should execute in an AppContainer
		wdm_driver = 0x2000,     // Driver uses WDM model
		guard_cf = 0x4000,     // Image supports Control Flow Guard.
		terminal_server_aware = 0x8000
	};

	enum class ImageFileMachine :u16
	{
		unknown = 0,
		target_host = 0x0001,	// Useful for indicating we want to interact with the host and not a WoW guest.
		i386 = 0x014c,	// Intel 386.
		r3000 = 0x0162,	// MIPS little-endian, 0x160 big-endian
		r4000 = 0x0166,	// MIPS little-endian
		r10000 = 0x0168,	// MIPS little-endian
		wcemipsv2 = 0x0169,	// MIPS little-endian WCE v2
		alpha = 0x0184,	// Alpha_AXP
		sh3 = 0x01a2,	// SH3 little-endian
		sh3dsp = 0x01a3,
		sh3e = 0x01a4,	// SH3E little-endian
		sh4 = 0x01a6,	// SH4 little-endian
		sh5 = 0x01a8,	// SH5
		arm = 0x01c0,	// ARM Little-Endian
		thumb = 0x01c2,	// ARM Thumb/Thumb-2 Little-Endian
		armnt = 0x01c4,	// ARM Thumb-2 Little-Endian
		am33 = 0x01d3,
		powerpc = 0x01F0,	// IBM PowerPC Little-Endian
		powerpcfp = 0x01f1,
		ia64 = 0x0200,	// Intel 64
		mips16 = 0x0266,	// MIPS
		alpha64 = 0x0284,	// ALPHA64
		mipsfpu = 0x0366,	// MIPS
		mipsfpu16 = 0x0466,	// MIPS
		// axp64       = alpha64,
		tricore = 0x0520,	// Infineon
		cef = 0x0CEF,
		ebc = 0x0EBC,	// EFI Byte Code
		amd64 = 0x8664,	// AMD64 (K8)
		m32r = 0x9041,	// M32R little-endian
		arm64 = 0xAA64,	// ARM64 Little-Endian
		cee = 0xC0EE
	};

	enum class ImageFileFlag :u16
	{
		relocs_stripped = 0x0001,//Relocation info stripped from file.
		executable_image = 0x0002,//File is executable  (i.e. no unresolved external references).
		line_nums_stripped = 0x0004,//Line nunbers stripped from file.
		local_syms_stripped = 0x0008,//Local symbols stripped from file.
		aggresive_ws_trim = 0x0010,//Aggressively trim working set
		large_address_aware = 0x0020,//App can handle >2gb addresses
		bytes_reversed_lo = 0x0080,//Bytes of machine word are reversed.
		_32bit_machine = 0x0100,//32 bit word machine.
		debug_stripped = 0x0200,//Debugging info stripped from file in .DBG file
		removable_run_from_swap = 0x0400,//If Image is on removable media, copy and run from the swap file.
		net_run_from_swap = 0x0800,//If Image is on Net, copy and run from the swap file.
		system = 0x1000,//System File.
		dll = 0x2000,//File is a DLL.
		up_system_only = 0x4000,//File should only be run on a UP machine
		bytes_reversed_hi = 0x8000 //Bytes of machine word are reversed.
	};

	struct ImageDataDirectory
	{
		u32   VirtualAddress;
		u32   Size;
	};

	template<u8 Bits>struct ImageOptionalHeader;

	template<>
	struct ImageOptionalHeader<64>
	{
		u16   Magic;
		u8    MajorLinkerVersion;
		u8    MinorLinkerVersion;
		u32   SizeOfCode;
		u32   SizeOfInitializedData;
		u32   SizeOfUninitializedData;
		u32   AddressOfEntryPoint;
		u32   BaseOfCode;
		u64   ImageBase;
		u32   SectionAlignment;
		u32   FileAlignment;
		u16   MajorOperatingSystemVersion;
		u16   MinorOperatingSystemVersion;
		u16   MajorImageVersion;
		u16   MinorImageVersion;
		u16   MajorSubsystemVersion;
		u16   MinorSubsystemVersion;
		u32   Win32VersionValue;
		u32   SizeOfImage;
		u32   SizeOfHeaders;
		u32   CheckSum;
		ImageSubsystem   Subsystem;
		ImageDllCharacteristicsFlag   DllCharacteristics;
		u64   SizeOfStackReserve;
		u64   SizeOfStackCommit;
		u64   SizeOfHeapReserve;
		u64   SizeOfHeapCommit;
		u32   LoaderFlags;
		u32   NumberOfRvaAndSizes;
		std::array<ImageDataDirectory, 16> DataDirectory;
	};

	template<>
	struct ImageOptionalHeader<32>
	{
		u16   Magic;
		u8    MajorLinkerVersion;
		u8    MinorLinkerVersion;
		u32   SizeOfCode;
		u32   SizeOfInitializedData;
		u32   SizeOfUninitializedData;
		u32   AddressOfEntryPoint;
		u32   BaseOfCode;
		u32   BaseOfData;
		u32   ImageBase;
		u32   SectionAlignment;
		u32   FileAlignment;
		u16   MajorOperatingSystemVersion;
		u16   MinorOperatingSystemVersion;
		u16   MajorImageVersion;
		u16   MinorImageVersion;
		u16   MajorSubsystemVersion;
		u16   MinorSubsystemVersion;
		u32   Win32VersionValue;
		u32   SizeOfImage;
		u32   SizeOfHeaders;
		u32   CheckSum;
		ImageSubsystem   Subsystem;
		ImageDllCharacteristicsFlag   DllCharacteristics;
		u32   SizeOfStackReserve;
		u32   SizeOfStackCommit;
		u32   SizeOfHeapReserve;
		u32   SizeOfHeapCommit;
		u32   LoaderFlags;
		u32   NumberOfRvaAndSizes;
		std::array<ImageDataDirectory, 16> DataDirectory;
	};

	struct ImageFileHeader
	{
		ImageFileMachine   Machine;
		u16   NumberOfSections;
		u32   TimeDateStamp;
		u32   PointerToSymbolTable;
		u32   NumberOfSymbols;
		u16   SizeOfOptionalHeader;
		ImageFileFlag   Characteristics;
	};

	template<u8 Bits>
	struct ImageNtHeader
	{
		u32 Signature;
		ImageFileHeader FileHeader;
		ImageOptionalHeader<Bits> OptionalHeader;
	};

	struct ImageDosHeader
	{
		u16                 e_magic;      // Magic number
		u16                 e_cblp;       // Bytes on last page of file
		u16                 e_cp;         // Pages in file
		u16                 e_crlc;       // Relocations
		u16                 e_cparhdr;    // Size of header in paragraphs
		u16                 e_minalloc;   // Minimum extra paragraphs needed
		u16                 e_maxalloc;   // Maximum extra paragraphs needed
		u16                 e_ss;         // Initial (relative) SS value
		u16                 e_sp;         // Initial SP value
		u16                 e_csum;       // Checksum
		u16                 e_ip;         // Initial IP value
		u16                 e_cs;         // Initial (relative) CS value
		u16                 e_lfarlc;     // File address of relocation table
		u16                 e_ovno;       // Overlay number
		std::array<u16, 4>  e_res;        // Reserved words
		u16                 e_oemid;      // OEM identifier (for e_oeminfo)
		u16                 e_oeminfo;    // OEM information; e_oemid specific
		std::array<u16, 10> e_res2;       // Reserved words
		u32                 e_lfanew;     // File address of new exe header
	};

	struct ImageExportDirectory
	{
		u32   Characteristics;
		u32   TimeDateStamp;
		u16   MajorVersion;
		u16   MinorVersion;
		u32   Name;
		u32   Base;
		u32   NumberOfFunctions;
		u32   NumberOfNames;
		u32   AddressOfFunctions;     // RVA from base of image
		u32   AddressOfNames;         // RVA from base of image
		u32   AddressOfNameOrdinals;  // RVA from base of image
	};

	struct ListEntry
	{
		ListEntry* Flink;
		ListEntry* Blink;
	};

	struct UnicodeString
	{
		u16 Length;
		u16 MaximumLength;
		wchar_t* Buffer;
		Inline constexpr u16 size()const noexcept { return Length / sizeof(wchar_t); }
		Inline constexpr const wchar_t* data()const noexcept { return Buffer; }
		Inline constexpr const wchar_t& operator[](usize index)const noexcept { return Buffer[index]; }
		Inline constexpr operator std::wstring_view()const noexcept { return { data(), size() }; }
	};

	struct LdrDataTableEntry
	{
		ListEntry InLoadOrderLinks;
		ListEntry InMemoryOrderLinks;
		ListEntry InInitializationOrderLinks;
		void* DllBase;
		void* EntryPoint;
		u32 SizeOfImage;
		UnicodeString FullDllName;
		UnicodeString BaseDllName;

		Inline std::wstring_view name()const noexcept { return BaseDllName; }
		Inline std::wstring_view path()const noexcept { return FullDllName; }
		Inline LdrDataTableEntry* pNext()const noexcept { return reinterpret_cast<LdrDataTableEntry*>(InLoadOrderLinks.Flink); }
		Inline LdrDataTableEntry* pLast()const noexcept { return reinterpret_cast<LdrDataTableEntry*>(InLoadOrderLinks.Blink); }
	};

	struct MappedPeView
	{
		static constexpr u8 Bits = BITNESS;
	private:
		const u8* m_base;

		template<class T>Inline const T& get(usize offset)const noexcept { return *reinterpret_cast<const T*>(m_base + offset); }
		template<class T>Inline const T* getPointer(usize offset)const noexcept { return reinterpret_cast<const T*>(m_base + offset); }
	public:
		Inline MappedPeView(const void* base)noexcept :m_base{ reinterpret_cast<const u8*>(base) } { }

		Inline const u8* pBase()const noexcept { return m_base; }

		Inline const ImageDosHeader& dosHeader()const noexcept { return get<ImageDosHeader>(0); }
		Inline const ImageNtHeader<Bits>& ntHeader()const noexcept { return get<ImageNtHeader<Bits>>(dosHeader().e_lfanew); }
		Inline const ImageOptionalHeader<Bits>& optHeader()const noexcept { return ntHeader().OptionalHeader; }

		Inline const ImageDataDirectory& dataDirectory(u8 index)const noexcept { return optHeader().DataDirectory[index]; }
		Inline const ImageDataDirectory& dataDirectoryExport()const noexcept { return dataDirectory(0); }

		Inline const ImageExportDirectory& exportDir()const noexcept { return get<ImageExportDirectory>(dataDirectoryExport().VirtualAddress); }

		Inline u32 functionNamesCount()const noexcept { return dataDirectoryExport().Size ? exportDir().NumberOfNames : 0; }
		Inline u32 ordinalBase()const noexcept { return exportDir().Base; }

		Inline const u32* pFunctionTable()const noexcept { return getPointer<u32>(exportDir().AddressOfFunctions); }
		Inline const u16* pOrdinalTable()const noexcept { return getPointer<u16>(exportDir().AddressOfNameOrdinals); }
		Inline const u32* pNameTable()const noexcept { return getPointer<u32>(exportDir().AddressOfNames); }

		Inline u32 functionOrdinal(usize index)const noexcept { return ordinalBase() + pOrdinalTable()[index]; }
		Inline const char* functionName(usize index)const noexcept { return getPointer<const char>(pNameTable()[index]); }
		Inline const void* functionAddress(usize index)const noexcept { return getPointer<void>(pFunctionTable()[pOrdinalTable()[index]]); }

		template<FixedString name>
		Inline bool getFunctionIndex(u32& result)const noexcept
		{
			const u32 count{ functionNamesCount() };
#if 0
			for (u32 i{}; i != count; i++)
				if (std::string_view{ functionName(i) } == std::string_view{ name })
				{
					result = i;
					return true;
				}
#else
			using hash_t = random_hasher<Fnv64::hash(__DATE__ __TIME__) ^ Fnv64::hash(FUNCTION_NAME), 100>;
			static constexpr auto ct_hash = hash_t::hash(std::string_view(name.data(), name.size()));
			for (u32 i{}; i != count; i++)
				if (hash_t::hash(functionName(i)) == ct_hash)
				{
					result = i;
					return true;
				}
#endif
			return false;
		}

		template<class T, FixedString name>
		Inline T getFunctionLocalAddress()const noexcept
		{
			u32 index;
			if (getFunctionIndex<name>(index))
				return reinterpret_cast<T>(const_cast<void*>(functionAddress(index)));
			else
				return {};
		}
	};

	struct PebLdrData
	{
		u32 Length;
		u32 Initialized;
		void* SsHandle;
		ListEntry InLoadOrderModuleList;
		ListEntry InMemoryOrderModuleList;
		ListEntry InInitializationOrderModuleList;
		usize EntryInProgress;
		u32 ShutdownInProgress;
		usize ShutdownThreadId;
	};

	struct ThisPeb
	{
		u8 InheritedAddressSpace;
		u8 ReadImageFileExecOptions;
		u8 BeingDebugged;
		u8 BitField;
		u8 Padding0[4];
		void* Mutant;
		void* ImageBaseAddress;
		PebLdrData* Ldr;
	};

	Inline ThisPeb& thisPeb()noexcept { return *(ThisPeb*)__readgsqword(0x60); }

	struct LocalModules
	{
		struct Iterator
		{
			Inline Iterator(LdrDataTableEntry* ptr)noexcept :m_ptr{ ptr } {}
			Inline Iterator& operator++() noexcept { m_ptr = m_ptr->pNext(); return *this; }

			Inline bool operator!=(Iterator rhs)const noexcept { return m_ptr != rhs.m_ptr; }
			Inline bool operator==(Iterator rhs)const noexcept { return m_ptr == rhs.m_ptr; }
			Inline LdrDataTableEntry& operator*() const noexcept { return *m_ptr; }
		private:
			LdrDataTableEntry* m_ptr;
		};
		ListEntry* m_pBegin;
		ListEntry* m_pEnd;
		Inline LocalModules()noexcept :m_pBegin{ thisPeb().Ldr->InLoadOrderModuleList.Flink }, m_pEnd{ m_pBegin->Blink } {}
		Inline Iterator begin()const noexcept { return reinterpret_cast<LdrDataTableEntry*>(m_pBegin); }
		Inline Iterator end()const noexcept { return reinterpret_cast<LdrDataTableEntry*>(m_pEnd); }
	};

	namespace SyscallIndexGrabber
	{
		Inline bool hasValidSig(const void* pFunc) noexcept
		{
			//4C 8B D1       mov     r10, rcx
			//B8 5B 00 00 00 mov     eax, 5Bh
			return *reinterpret_cast<const u32*>(pFunc) == 0xb8d18b4c;
		}

		Inline u32 indexAt(const void* pFunc)noexcept
		{
			return *reinterpret_cast<const u32*>(reinterpret_cast<const u8*>(pFunc) + 4);
		}

		template<FixedString prefix>
			requires(prefix.size() == 2)
		Inline u32 get(const void* pFunc, MappedPeView pe) noexcept
		{
			constexpr u16 uPrefix{ u16((prefix[1] << 8) | prefix[0]) };
			if (hasValidSig(pFunc))
				return indexAt(pFunc);
			const void* pValidAddr{};
			u32 validIndex{};

			const u32 count{ pe.functionNamesCount() };
			for (u32 i{}; i != count; ++i)
			{
				const u8* addr{ reinterpret_cast<const u8*>(pe.functionAddress(i)) };
				std::string_view name{ pe.functionName(i) };

				if (name.size() >= prefix.size() && *(u16*)name.data() == uPrefix && hasValidSig(addr))
				{
					if (!pValidAddr)
					{
						pValidAddr = addr;
						validIndex = indexAt(addr);
					}
					else if (validIndex == indexAt(addr))
						pValidAddr = nullptr;
					else if (std::abs((const u8*)pValidAddr - (const u8*)pFunc) > std::abs((const u8*)addr - (const u8*)pFunc))
					{
						pValidAddr = addr;
						validIndex = indexAt(addr);
					}
				}
			}
			i64 offset{};

			for (u32 i{}; i != count; ++i)
			{
				const u8* addr{ reinterpret_cast<const u8*>(pe.functionAddress(i)) };
				std::string_view name{ pe.functionName(i) };

				if (name.size() >= prefix.size() && *(u16*)name.data() == uPrefix)
				{
					if (addr <= pFunc && addr > pValidAddr)
						++offset;
					else if (addr >= pFunc && addr < pValidAddr)
						--offset;
				}
			}

			return static_cast<u32>(validIndex + offset);
		}
	};
}

namespace details
{
	template<FixedString FunctionName, FixedString Prefix>
	Inline u32 getSyscallIndex()noexcept
	{
		for (const Windows::LdrDataTableEntry& moduleEntry : Windows::LocalModules{})
		{
			const Windows::MappedPeView pe{ moduleEntry.DllBase };
			const void* pFunc{ pe.getFunctionLocalAddress<const void*, FunctionName>() };
			if (pFunc)
				return Windows::SyscallIndexGrabber::get<Prefix>(pFunc, pe);
		}
		UNREACHABLE;
	}
}
template<FixedString name>Inline u32 getSyscallIndexNtdll() { return details::getSyscallIndex<name, "Zw">(); }
template<FixedString name>Inline u32 getSyscallIndexNtdllNt() { return details::getSyscallIndex<name, "Nt">(); }

template<FixedString name>Inline u32 getSyscallIndexWin32u() { return details::getSyscallIndex<name, "Nt">(); }

#include <cstdlib>
#include <type_traits>
#include <cstdint>

namespace detail
{
	extern "C" void* _syscaller_stub();

	template <typename... Args>
	static inline auto syscall_stub_helper(
		Args... args
	) -> void*
	{
		auto fn = reinterpret_cast<void* (*)(Args...)>(&_syscaller_stub);
		return fn(args...);
	}

	template <std::size_t argc, typename>
	struct argument_remapper
	{
		// At least 5 params
		template<
			typename First,
			typename Second,
			typename Third,
			typename Fourth,
			typename... Pack
		>
		static auto do_call(
			std::uint32_t idx,
			First first,
			Second second,
			Third third,
			Fourth fourth,
			Pack... pack
		) -> void*
		{
			return syscall_stub_helper(first, second, third, fourth, idx, nullptr, pack...);
		}
	};

	template <std::size_t Argc>
	struct argument_remapper<Argc, std::enable_if_t<Argc <= 4>>
	{
		// 4 or less params
		template<
			typename First = void*,
			typename Second = void*,
			typename Third = void*,
			typename Fourth = void*
		>
		static auto do_call(
			std::uint32_t idx,
			First first = First{},
			Second second = Second{},
			Third third = Third{},
			Fourth fourth = Fourth{}
		) -> void*
		{
			return syscall_stub_helper(first, second, third, fourth, idx, nullptr);
		}
	};
}

template<typename Return, typename... Args>
static inline auto do_syscall(
	std::uint32_t idx,
	Args... args
) -> Return
{
	using mapper = detail::argument_remapper<sizeof...(Args), void>;
	return (Return)mapper::do_call(idx, args...);
}






