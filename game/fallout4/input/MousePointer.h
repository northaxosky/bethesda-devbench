#pragma once

#include "tools/input/InputTool.h"

namespace dvb::fallout4
{
	json MousePointerStatus();
	json MoveMousePointer(tools::input::PointerPosition a_target);
}
