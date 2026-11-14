#pragma once

#include "Host.h"
#include "tools/input/InputTool.h"

namespace dvb::fallout4
{
	// AE 1.11.240 only; construction patches the input poll call sites.
	InputBinding MakeInputBinding();
}
