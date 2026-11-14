#pragma once

#include "tools/input/InputTool.h"

namespace dvb::fallout4
{
	// AE 1.11.240 only. Construction patches the engine's input poll call sites;
	// device pointers are resolved only when a ready InputService dispatches.
	tools::input::InputBackend MakeInputBackend();
}
