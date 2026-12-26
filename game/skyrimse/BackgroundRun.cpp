#include "BackgroundRun.h"

#include "platform/ProcessWindow.h"

namespace dvb::skyrimse::BackgroundRun
{
	namespace
	{
		// Reads the setting list the engine filled at startup; safe off-thread.
		RE::Setting* Find()
		{
			return RE::GetINISetting("bAlwaysActive:General");
		}
	}

	std::optional<bool> AlwaysActive()
	{
		if (const auto* setting = Find())
			return setting->GetBool();
		return std::nullopt;
	}

	bool SetAlwaysActive(bool a_enabled)
	{
		auto* setting = Find();
		if (setting)
			setting->data.b = a_enabled;
		return setting != nullptr;
	}

	bool UpdatesPaused()
	{
		return !AlwaysActive().value_or(false) && !platform::IsMainThreadActive();
	}
}
