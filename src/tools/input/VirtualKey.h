#pragma once

#include "KeyboardInputState.h"

#include <cstdint>
#include <optional>

namespace dvb::tools::input
{
	// Fallout 4's keyboard device and control map use Windows virtual-key codes.
	std::optional<std::uint16_t> VirtualKeyOfScanCode(std::uint16_t a_scancode);

	// Mouse codes pass through; empty when a key has no virtual-key code.
	std::optional<EngineButton> VirtualKeyEngineButtonOf(std::uint16_t a_code);
}
