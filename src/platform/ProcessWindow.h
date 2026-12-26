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
}
