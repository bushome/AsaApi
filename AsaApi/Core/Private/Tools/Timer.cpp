#include "Timer.h"

#include "../IBaseApi.h"

#include <Timer.h>

#include <Logger/Logger.h>

#include <algorithm>
#include <condition_variable>
#include <iterator>
#include <thread>

namespace
{
	// An async recurring timer: it runs on its own thread, so it can't sit in timer_funcs_. Kept here rather
	// than in Timer.h so the public header's layout doesn't change.
	struct AsyncTimer
	{
		FString identifier;
		FString moduleName;

		std::mutex mutex;
		std::condition_variable wake;
		bool cancelled = false; // set by UnloadTimer / UnloadAllTimers / plugin unload; guarded by mutex
		bool done = false;      // the thread has released the plugin's callback; guarded by mutex
		std::thread::id worker; // guarded by mutex
	};

	std::mutex async_timers_mutex;
	std::vector<std::shared_ptr<AsyncTimer>> async_timers;

	void FinishAsyncTimer(const std::shared_ptr<AsyncTimer>& timer)
	{
		{
			std::lock_guard<std::mutex> lock(timer->mutex);
			timer->done = true;
		}
		timer->wake.notify_all();

		std::lock_guard<std::mutex> lock(async_timers_mutex);
		std::erase(async_timers, timer);
	}

	template <typename Predicate>
	void CancelAsyncTimers(Predicate matches)
	{
		std::lock_guard<std::mutex> lock(async_timers_mutex);
		for (const auto& timer : async_timers)
		{
			if (!matches(*timer))
				continue;

			{
				std::lock_guard<std::mutex> timer_lock(timer->mutex);
				timer->cancelled = true;
			}
			timer->wake.notify_all();
		}
	}
} // namespace

namespace API
{
	Timer::Timer()
	{
		game_api->GetCommands()->AddOnTimerCallback("API.TimerUpdate", std::bind(&Timer::Update, this));
	}

	Timer::~Timer()
	{
		// Runs as a static destructor, after DllMain(DLL_PROCESS_DETACH) has already released game_api
		if (game_api)
			game_api->GetCommands()->RemoveOnTimerCallback("API.TimerUpdate");
	}

	Timer& Timer::Get()
	{
		static Timer instance;
		return instance;
	}

	void Timer::DelayExecuteInternal(const std::function<void()>& callback, int delay_seconds, const FString& identifier, const FString& moduleName)
	{
		const auto now = Clock::now();
		const auto exec_time = now + std::chrono::seconds(delay_seconds);

		auto timer = std::make_shared<TimerFunc>(exec_time, callback, true, 1, 0, identifier, moduleName);

		std::lock_guard<std::mutex> lock(timers_mutex_);
		timer_funcs_.emplace_back(std::move(timer));
	}

	void Timer::RecurringExecuteInternal(const std::function<void()>& callback, int execution_interval,
		int execution_counter, bool async, const FString& identifier, const FString& moduleName)
	{
		if (async)
		{
			// Registered so UnloadTimer, UnloadAllTimers and plugin unload can stop it. Before, the thread had
			// no identifier or module, couldn't be stopped, and kept calling into the plugin after it was freed.
			auto timer = std::make_shared<AsyncTimer>();
			timer->identifier = identifier;
			timer->moduleName = moduleName;
			{
				std::lock_guard<std::mutex> lock(async_timers_mutex);
				async_timers.push_back(timer);
			}

			try
			{
				Log::GetLog()->info("Async timer '{}' started by {} (every {} s)", identifier.ToString(), moduleName.ToString(),
					execution_interval);

				std::thread([timer, callback = std::function<void()>(callback), execution_interval, execution_counter]() mutable
					{
						{
							std::lock_guard<std::mutex> lock(timer->mutex);
							timer->worker = std::this_thread::get_id();
						}

						while (execution_counter == -1 || execution_counter > 0)
						{
							{
								std::lock_guard<std::mutex> lock(timer->mutex);
								if (timer->cancelled)
									break;
							}

							try
							{
								callback();
							}
							catch (const std::exception& error)
							{
								Log::GetLog()->error("Async timer '{}' threw: {}", timer->identifier.ToString(), error.what());
							}
							catch (...)
							{
								Log::GetLog()->error("Async timer '{}' threw an unknown exception", timer->identifier.ToString());
							}

							if (execution_counter > 0 && --execution_counter == 0)
								break;

							std::unique_lock<std::mutex> lock(timer->mutex);
							if (timer->wake.wait_for(lock, std::chrono::seconds(execution_interval), [&timer] { return timer->cancelled; }))
								break;
						}

						// Release the callback and its captures before allowing the owning DLL to unload.
						callback = nullptr;
						FinishAsyncTimer(timer);
					}).detach();
			}
			catch (...)
			{
				// Thread startup can fail after registration. A waiter must not be left waiting on that entry.
				FinishAsyncTimer(timer);
				throw;
			}
		}
		else
		{
			const auto now = Clock::now();
			auto timer = std::make_shared<TimerFunc>(now, callback, false, execution_counter, execution_interval, identifier, moduleName);

			std::lock_guard<std::mutex> lock(timers_mutex_);
			timer_funcs_.emplace_back(std::move(timer));
		}
	}

	void Timer::UnloadTimerInternal(const FString& identifier)
	{
		CancelAsyncTimers([&identifier](const AsyncTimer& timer) { return timer.identifier.Equals(identifier); });

		// The removed entries are destroyed after the lock is released: a callback's captures
		// may themselves call back into the timer from their destructors.
		std::vector<std::shared_ptr<TimerFunc>> removed;
		{
			std::lock_guard<std::mutex> lock(timers_mutex_);

			const auto first_removed = std::stable_partition(timer_funcs_.begin(), timer_funcs_.end(),
				[&](const std::shared_ptr<TimerFunc>& data)
				{
					return !(data && data->identifier.Equals(identifier));
				});

			for (auto it = first_removed; it != timer_funcs_.end(); ++it)
				(*it)->cancelled = true;

			removed.assign(std::make_move_iterator(first_removed), std::make_move_iterator(timer_funcs_.end()));
			timer_funcs_.erase(first_removed, timer_funcs_.end());
		}
	}

	void Timer::UnloadTimersFromModule(const FString& moduleName)
	{
		CancelAsyncTimers([&moduleName](const AsyncTimer& timer) { return timer.moduleName.Equals(moduleName); });

		std::vector<std::shared_ptr<TimerFunc>> removed;
		{
			std::lock_guard<std::mutex> lock(timers_mutex_);

			const auto first_removed = std::stable_partition(timer_funcs_.begin(), timer_funcs_.end(),
				[&](const std::shared_ptr<TimerFunc>& data)
				{
					return !(data && data->moduleName.Equals(moduleName));
				});

			for (auto it = first_removed; it != timer_funcs_.end(); ++it)
				(*it)->cancelled = true;

			removed.assign(std::make_move_iterator(first_removed), std::make_move_iterator(timer_funcs_.end()));
			timer_funcs_.erase(first_removed, timer_funcs_.end());
		}
	}

	bool Timer::WaitForAsyncTimers(const FString& moduleName, std::chrono::milliseconds timeout)
	{
		const auto deadline = std::chrono::steady_clock::now() + timeout;
		for (;;)
		{
			std::vector<std::shared_ptr<AsyncTimer>> pending;
			{
				std::lock_guard<std::mutex> lock(async_timers_mutex);
				for (const auto& timer : async_timers)
				{
					if (!timer->moduleName.Equals(moduleName))
						continue;

					std::lock_guard<std::mutex> timer_lock(timer->mutex);
					if (timer->done)
						continue;

					timer->cancelled = true;
					timer->wake.notify_all();
					pending.push_back(timer);
				}
			}

			if (pending.empty())
				return true;

			for (const auto& timer : pending)
			{
				std::unique_lock<std::mutex> lock(timer->mutex);
				if (timer->worker == std::this_thread::get_id())
					return false;

				if (!timer->wake.wait_until(lock, deadline, [&timer] { return timer->done; }))
					return false;
			}
			// A running callback can register another timer before it exits. Drain it within the same deadline.
			if (std::chrono::steady_clock::now() >= deadline)
				return false;
		}
	}

	void Timer::Update()
	{
		const auto now = Clock::now();

		// The timers due in this pass are collected under the lock and called after it is
		// released, so a callback is free to add or remove timers.
		std::vector<std::shared_ptr<TimerFunc>> due;
		bool any_finished = false;
		{
			std::lock_guard<std::mutex> lock(timers_mutex_);

			if (timer_funcs_.empty())
			{
				return;
			}

			for (const auto& data : timer_funcs_)
			{
				if (data == nullptr || data->finished)
				{
					// Left over from a pass that a throwing callback cut short: remove, never re-run
					any_finished = true;
					continue;
				}

				if (now < data->next_time)
				{
					continue;
				}

				if (data->exec_once)
				{
					data->finished = true;
				}
				else if (data->execution_counter > 0)
				{
					// The last run and the removal now happen in the same pass
					if (--data->execution_counter == 0)
					{
						data->finished = true;
					}

					data->next_time = now + std::chrono::seconds(data->execution_interval);
				}
				else if (data->execution_counter == -1)
				{
					data->next_time = now + std::chrono::seconds(data->execution_interval);
				}
				else
				{
					// No runs left (or an invalid counter): drop it without calling it
					data->finished = true;
					any_finished = true;
					continue;
				}

				any_finished = any_finished || data->finished;
				due.push_back(data);
			}
		}

		for (const auto& data : due)
		{
			// A callback earlier in this pass may have removed this timer
			if (!data->cancelled)
			{
				// A throwing callback is logged; the other timers in this pass still run
				try
				{
					data->callback();
				}
				catch (const std::exception& error)
				{
					Log::GetLog()->error("Timer '{}' from {} threw: {}", data->identifier.ToString(), data->moduleName.ToString(), error.what());
				}
				catch (...)
				{
					Log::GetLog()->error("Timer '{}' from {} threw an unknown exception", data->identifier.ToString(), data->moduleName.ToString());
				}
			}
		}

		if (any_finished)
		{
			// Finished timers stay listed until here so UnloadTimer can still find and cancel them
			// during the pass. They are destroyed after the lock is released.
			std::vector<std::shared_ptr<TimerFunc>> retired;
			{
				std::lock_guard<std::mutex> lock(timers_mutex_);

				const auto first_retired = std::stable_partition(timer_funcs_.begin(), timer_funcs_.end(),
					[](const std::shared_ptr<TimerFunc>& data)
					{
						return data && !data->finished;
					});

				retired.assign(std::make_move_iterator(first_retired), std::make_move_iterator(timer_funcs_.end()));
				timer_funcs_.erase(first_retired, timer_funcs_.end());
			}
		}
	}
} // namespace API
