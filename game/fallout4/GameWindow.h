#pragma once

#include "Config.h"
#include "Json.h"

namespace dvb::fallout4::GameWindow
{
	void Configure(const Config& a_config);

	json Snapshot();
}
