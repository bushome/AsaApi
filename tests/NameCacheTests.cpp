// Stand-alone test for the lookups Fields.h remembers. Uses the real Fields.h and NameCache.h with a stand-in for the
// API's offsets cache, so it needs Windows but not the game:
//   cl /nologo /std:c++20 /EHsc /O2 /DARK_EXPORTS /I..\AsaApi\Core\Public /I..\AsaApi\Core\Public\API\UE NameCacheTests.cpp
#include <API/Fields.h>

#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
	int failures = 0;
	std::atomic<int> lookups{0};

	void Expect(bool ok, const char* what)
	{
		std::printf("%s  %s\n", ok ? "ok    " : "FAILED", what);
		failures += !ok;
	}

	struct Object
	{
		int first = 11;
		int second = 22;
		unsigned int bits = 0;
		bool legacy = false;
	};

	int __fastcall AddMember(DWORD64 self, int value) { return reinterpret_cast<Object*>(self)->first + value; }
	int __fastcall AddStatic(int a, int b) { return a + b; }
	int global_value = 77;

	template <typename F>
	int LookupsIn(F&& run)
	{
		const int before = lookups;
		run();
		return lookups - before;
	}

	std::string Runtime(const char* name) { return name; }

	template <int I>
	int ReadMany(Object& object)
	{
		// 64 names that each exist as a literal of their own
		static constexpr char name[] = {'O', '.', 'm', static_cast<char>('0' + I / 10), static_cast<char>('0' + I % 10), 0};
		return *GetNativePointerField<int*>(&object, name) == (I % 2 ? 22 : 11) ? 0 : 1;
	}

	template <int... I>
	int ReadAll(Object& object, std::integer_sequence<int, I...>) { return (ReadMany<I>(object) + ...); }
}

DWORD64 GetAddress(const void* base, const std::string& name)
{
	++lookups;
	const auto address = reinterpret_cast<DWORD64>(base);
	if (name == "O.first") return address + offsetof(Object, first);
	if (name == "O.second") return address + offsetof(Object, second);
	if (name.starts_with("O.m")) return address + ((name[4] - '0') % 2 ? offsetof(Object, second) : offsetof(Object, first));
	throw std::runtime_error("missing " + name);
}

LPVOID GetAddress(const std::string& name)
{
	++lookups;
	if (name == "O.first") return reinterpret_cast<LPVOID>(&AddMember); // same text as the field
	if (name == "O.Static") return reinterpret_cast<LPVOID>(&AddStatic);
	return nullptr;
}

LPVOID GetDataAddress(const std::string& name)
{
	++lookups;
	return name == "O.first" ? &global_value : nullptr;
}

BitField GetBitField(const void* base, const std::string& name)
{
	++lookups;
	const DWORD position = name == "O.bitA" ? 3 : 7;
	return {reinterpret_cast<DWORD64>(base) + offsetof(Object, bits), position, name == "O.wide" ? 5u : 1u, 4};
}

BitField GetBitField(LPVOID base, const std::string& name) { return GetBitField(static_cast<const void*>(base), name); }

int main()
{
	Object object;
	Object other;
	other.first = 100;

	const auto first = [](Object& o) -> int& { return *GetNativePointerField<int*>(&o, "O.first"); };
	Expect(LookupsIn([&] { for (int i = 0; i < 100; ++i) first(object) = 11; }) == 1, "a field is looked up once");
	Expect(first(object) == 11 && first(other) == 100, "and read from the object it is asked for");
	Expect(LookupsIn([&] { for (int i = 0; i < 5; ++i) (void)GetNativeField<int>(&object, Runtime("O.second")); }) == 5
		&& GetNativeField<int>(&object, Runtime("O.second")) == 22, "a name built at run time is looked up each time");

	const auto call = [&] { return NativeCall<int, int>(&object, "O.first", 5); };
	Expect(call() == 16 && LookupsIn([&] { (void)call(); }) == 0, "a function with the same name text as a field keeps its own entry");
	Expect(first(object) == 11, "and so does the field");
	Expect(NativeCall<int, int, int>(nullptr, "O.Static", 2, 3) == 5, "a static function");
	Expect(DataValue<int>("O.first")() == 77, "a global");

	const auto missing = [] { return AsaApi::detail::FunctionAddress("O.Missing"); };
	Expect(LookupsIn([&] { Expect(missing() == nullptr && missing() == nullptr, "a missing function stays missing"); }) == 2,
		"and is reported each time");
	int thrown = 0;
	for (int i = 0; i < 2; ++i)
	{
		try { (void)GetNativeField<int>(&object, "O.gone"); }
		catch (const std::runtime_error&) { ++thrown; }
	}
	Expect(thrown == 2, "a missing field throws each time");

	const auto bit_a = [](Object& o) { return BitFieldValue<bool, unsigned int>{&o, "O.bitA"}; };
	const auto wide = [](Object& o) { return BitFieldValue<unsigned int, unsigned int>{&o, "O.wide"}; };
	bit_a(object) = true;
	wide(object) = 21;
	Expect(object.bits == ((1u << 3) | (21u << 7)), "bitfields are written to the right bits");
	Expect(LookupsIn([&] { Expect(bit_a(object)() && wide(object)() == 21 && !bit_a(other)(), "and read back"); }) == 0, "without a lookup");
	Expect(BitFieldValue<bool, unsigned int>(&object, Runtime("O.bitA")).Get(), "a bitfield name built at run time");

	const auto local = [&](char last)
	{
		const char name[] = {'O', '.', 'm', '0', last, 0};
		return *GetNativePointerField<int*>(&object, name);
	};
	Expect(local('0') == 11 && local('1') == 22 && local('0') == 11, "a const array on the stack is never remembered");
	static char writable[] = "O.m00";
	const auto from_writable = [&] { return *GetNativePointerField<int*>(&object, writable); };
	const int before = from_writable();
	writable[4] = '1';
	Expect(before == 11 && from_writable() == 22, "and neither is a name that can change");

	std::atomic<int> wrong{0};
	{
		std::vector<std::jthread> threads;
		for (int t = 0; t < 4; ++t)
		{
			threads.emplace_back([&]
			{
				Object mine;
				for (int i = 0; i < 20000; ++i)
					wrong += ReadAll(mine, std::make_integer_sequence<int, 64>{});
			});
		}
	}
	Expect(wrong == 0, "four threads, 64 names: no wrong address");

	std::printf(failures ? "%d FAILED\n" : "ALL OK\n", failures);
	return failures != 0;
}
