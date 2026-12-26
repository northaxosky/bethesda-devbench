#pragma once

#include <cstdint>

namespace dvb::platform
{
	struct ThrottlingResult
	{
		bool          ok = false;
		std::uint32_t error = 0;  ///< GetLastError when !ok
	};

	// Opts out of EcoQoS execution-speed and timer-resolution throttling.
	ThrottlingResult DisablePowerThrottling() noexcept;

	bool IsForegroundOwnedByCurrentProcess() noexcept;

	// Call once on the game's main thread, before IsMainThreadActive.
	void RecordMainThread() noexcept;

	// Any thread: the main thread's GetActiveWindow() is non-null.
	bool IsMainThreadActive() noexcept;
}
