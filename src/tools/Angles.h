#pragma once

#include <numbers>

namespace dvb::tools
{
	inline constexpr double kDegToRad = std::numbers::pi / 180.0;
	inline constexpr double kRadToDeg = 180.0 / std::numbers::pi;
}