#pragma once

#include <chrono>
#include <cmath>

namespace dvb
{
	[[nodiscard]] inline double WallNowMs()
	{
		return std::chrono::duration<double, std::milli>(
				   std::chrono::steady_clock::now().time_since_epoch())
		    .count();
	}

	// A broken multiplier freezes game-time accounting rather than corrupting it.
	[[nodiscard]] inline double SanitizedTimeScale(float a_timeScale)
	{
		return std::isfinite(a_timeScale) && a_timeScale > 0.0F ? a_timeScale : 0.0;
	}
}
