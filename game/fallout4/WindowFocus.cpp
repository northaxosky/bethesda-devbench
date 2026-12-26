#include "WindowFocus.h"

#include "platform/ProcessWindow.h"

#include <atomic>

namespace dvb::fallout4::WindowFocus
{
	namespace
	{
		std::atomic<bool> g_throttlingDisabled{ false };
	}

	void Configure(const Config& a_config)
	{
		if (!a_config.disablePowerThrottling)
			return;
		const auto result = platform::DisablePowerThrottling();
		g_throttlingDisabled = result.ok;
		if (result.ok)
			REX::INFO("{}", "devbench: process power throttling disabled");
		else
			REX::WARN("devbench: disabling power throttling failed (error {})", result.error);
	}

	json Snapshot()
	{
		return json{
			{ "foreground", platform::IsForegroundOwnedByCurrentProcess() },
			{ "powerThrottlingDisabled", g_throttlingDisabled.load() },
		};
	}
}