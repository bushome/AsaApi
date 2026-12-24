#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include <Windows.h>

#include "Base.h"

extern "C" IMAGE_DOS_HEADER __ImageBase;

// Remembers what the name in a wrapper resolved to, so only the first use of a name searches the offsets cache.
//
// Every wrapper passes its name as a string literal, and a literal keeps its address for as long as the plugin's DLL
// is loaded, so that address is the key. Each DLL has its own table. A name that isn't a literal is looked up as before.
namespace AsaApi::detail
{
	class NameCache
	{
	public:
		enum class Kind : std::uint64_t { Offset = 1, Function = 2, Data = 3, Bits = 4 };

		bool Find(const char* name, Kind kind, std::uint64_t& value) const
		{
			const std::uint64_t key = Key(name, kind);
			const Entry& entry = entries_[Slot(key)];
			value = entry.value.load(std::memory_order_relaxed);
			return (entry.check.load(std::memory_order_relaxed) ^ value) == key;
		}

		// Two threads may write one entry at the same time. A mixed-up pair doesn't add up to a key, so it is never used.
		void Store(const char* name, Kind kind, std::uint64_t value)
		{
			if (!IsLiteral(name))
				return;

			const std::uint64_t key = Key(name, kind);
			Entry& entry = entries_[Slot(key)];
			entry.value.store(value, std::memory_order_relaxed);
			entry.check.store(key ^ value, std::memory_order_relaxed);
		}

	private:
		struct Entry
		{
			std::atomic<std::uint64_t> check{0};
			std::atomic<std::uint64_t> value{0};
		};

		static constexpr std::size_t slot_bits = 11;

		// Addresses use 47 bits, so the kind fits above them. Equal names can share one literal, whatever they are used for.
		static std::uint64_t Key(const char* name, Kind kind)
		{
			return reinterpret_cast<std::uintptr_t>(name) | static_cast<std::uint64_t>(kind) << 56;
		}

		static std::size_t Slot(std::uint64_t key)
		{
			return static_cast<std::size_t>(key * 0x9E3779B97F4A7C15ull >> (64 - slot_bits));
		}

		// Only text in the read-only part of this DLL can't change. A const array on the stack looks like a literal to
		// the compiler, but another name can follow at the same address.
		static bool IsLiteral(const char* name)
		{
			MEMORY_BASIC_INFORMATION memory{};
			return VirtualQuery(name, &memory, sizeof(memory)) != 0 && memory.AllocationBase == &__ImageBase
				&& (memory.Protect & (PAGE_READONLY | PAGE_EXECUTE_READ)) != 0;
		}

		Entry entries_[std::size_t{1} << slot_bits]{};
	};

	inline constinit NameCache name_cache;

	// The first use of a name, kept out of line so that every wrapper only carries the short path
	__declspec(noinline) inline DWORD64 ResolveOffset(const void* base, const char* name)
	{
		const DWORD64 offset = ::GetAddress(static_cast<const void*>(nullptr), std::string(name));
		name_cache.Store(name, NameCache::Kind::Offset, offset);
		return reinterpret_cast<DWORD64>(base) + offset;
	}

	__declspec(noinline) inline LPVOID ResolveFunction(const char* name)
	{
		const LPVOID address = ::GetAddress(std::string(name));
		// Null means the name is missing (HooksDoNotThrow). That is reported each time, as before
		if (address != nullptr)
			name_cache.Store(name, NameCache::Kind::Function, reinterpret_cast<std::uint64_t>(address));
		return address;
	}

	__declspec(noinline) inline LPVOID ResolveData(const char* name)
	{
		const LPVOID address = ::GetDataAddress(std::string(name));
		if (address != nullptr)
			name_cache.Store(name, NameCache::Kind::Data, reinterpret_cast<std::uint64_t>(address));
		return address;
	}

	__declspec(noinline) inline BitField ResolveBitField(const void* base, const char* name)
	{
		BitField field = ::GetBitField(static_cast<const void*>(nullptr), std::string(name));
		// Anything that doesn't fit the packed form is looked up each time
		if (field.offset <= 0xFFFFFFFF && field.bit_position <= 0xFF && field.num_bits <= 0xFF && field.length <= 0xFF)
		{
			name_cache.Store(name, NameCache::Kind::Bits, field.offset << 32
				| static_cast<std::uint64_t>(field.bit_position) << 16
				| static_cast<std::uint64_t>(field.num_bits) << 8 | static_cast<std::uint64_t>(field.length));
		}
		field.offset += reinterpret_cast<DWORD64>(base);
		return field;
	}

	inline DWORD64 FieldAddress(const void* base, const char* name)
	{
		std::uint64_t offset;
		if (name_cache.Find(name, NameCache::Kind::Offset, offset))
			return reinterpret_cast<DWORD64>(base) + offset;
		return ResolveOffset(base, name);
	}

	inline LPVOID FunctionAddress(const char* name)
	{
		std::uint64_t address;
		if (name_cache.Find(name, NameCache::Kind::Function, address))
			return reinterpret_cast<LPVOID>(address);
		return ResolveFunction(name);
	}

	inline LPVOID DataAddress(const char* name)
	{
		std::uint64_t address;
		if (name_cache.Find(name, NameCache::Kind::Data, address))
			return reinterpret_cast<LPVOID>(address);
		return ResolveData(name);
	}

	inline bool FindFieldBits(const void* base, const char* name, BitField& field)
	{
		std::uint64_t packed;
		if (!name_cache.Find(name, NameCache::Kind::Bits, packed))
			return false;

		field.offset = reinterpret_cast<DWORD64>(base) + (packed >> 32);
		field.bit_position = static_cast<decltype(field.bit_position)>(packed >> 16 & 0xFF);
		field.num_bits = packed >> 8 & 0xFF;
		field.length = packed & 0xFF;
		return true;
	}

	inline BitField FieldBits(const void* base, const char* name)
	{
		BitField field;
		return FindFieldBits(base, name, field) ? field : ResolveBitField(base, name);
	}
}
