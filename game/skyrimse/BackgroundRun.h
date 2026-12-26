#pragma once

#include <optional>

namespace dvb::skyrimse::BackgroundRun
{
	// Live [General] bAlwaysActive; nullopt when the setting is absent.
	std::optional<bool> AlwaysActive();

	// Main thread only; sets the engine's value, not the INI; false when absent.
	bool SetAlwaysActive(bool a_enabled);

	// Any thread. Assumes the Fallout 4 Main::Run gate: inactive, no bAlwaysActive.
	bool UpdatesPaused();
}
