#pragma once

#include <optional>

namespace dvb::fallout4::BackgroundRun
{
	// Live [General] bAlwaysActive; nullopt when the setting is absent.
	std::optional<bool> AlwaysActive();

	// Main thread only; sets the engine's value, not the INI; false when absent.
	bool SetAlwaysActive(bool a_enabled);

	// Any thread. Main::Run skips its update while inactive without bAlwaysActive.
	bool UpdatesPaused();
}
