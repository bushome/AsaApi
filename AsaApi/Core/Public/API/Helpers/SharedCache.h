#pragma once

#include <unordered_map>

#include <Windows.h>

namespace API
{
	// map shared between threads
	template <typename Key, typename Value>
	class SharedCache
	{
	public:
		constexpr SharedCache() noexcept = default;
		SharedCache(const SharedCache&) = delete;
		SharedCache& operator=(const SharedCache&) = delete;

		~SharedCache()
		{
			delete map_;
		}

		bool Find(const Key& key, Value& value)
		{
			Lock lock(&lock_, false);
			if (map_ == nullptr)
				return false;

			const auto iter = map_->find(key);
			if (iter == map_->end())
				return false;

			value = iter->second;
			return true;
		}

		void Set(const Key& key, const Value& value)
		{
			Lock lock(&lock_, true);
			if (map_ == nullptr)
				map_ = new std::unordered_map<Key, Value>();

			(*map_)[key] = value;
		}

		void Erase(const Key& key)
		{
			Lock lock(&lock_, true);
			if (map_ != nullptr)
				map_->erase(key);
		}

	private:
		struct Lock
		{
			Lock(SRWLOCK* lock, bool exclusive)
				: lock_(lock), exclusive_(exclusive)
			{
				exclusive_ ? AcquireSRWLockExclusive(lock_) : AcquireSRWLockShared(lock_);
			}

			~Lock()
			{
				exclusive_ ? ReleaseSRWLockExclusive(lock_) : ReleaseSRWLockShared(lock_);
			}

			Lock(const Lock&) = delete;
			Lock& operator=(const Lock&) = delete;

			SRWLOCK* lock_;
			bool exclusive_;
		};

		SRWLOCK lock_ = SRWLOCK_INIT;
		std::unordered_map<Key, Value>* map_ = nullptr;
	};
}
