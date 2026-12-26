#pragma once

#include "Config.h"
#include "Json.h"

namespace dvb::fallout4::WindowFocus
{
	void Configure(const Config& a_config);

	json Snapshot();
}
