#include "platform/ProcessWindow.h"

#include <Windows.h>

#include <atomic>

namespace dvb::platform
{
	ThrottlingResult DisablePowerThrottling() noexcept
	{
		PROCESS_POWER_THROTTLING_STATE state{};
		state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
		state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED |
		                    PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
		state.StateMask = 0;
		if (::SetProcessInformation(
				::GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state)))
			return { true, 0 };
		return { false, ::GetLastError() };
	}

	bool IsForegroundOwnedByCurrentProcess() noexcept
	{
		DWORD      pid = 0;
		const HWND foreground = ::GetForegroundWindow();
		if (!foreground)
			return false;
		::GetWindowThreadProcessId(foreground, &pid);
		return pid == ::GetCurrentProcessId();
	}

	namespace
	{
		std::atomic<DWORD> g_mainThread{ 0 };
	}

	void RecordMainThread() noexcept
	{
		g_mainThread = ::GetCurrentThreadId();
	}

	bool IsMainThreadActive() noexcept
	{
		GUITHREADINFO info{ .cbSize = sizeof(info) };
		const DWORD   thread = g_mainThread;
		return thread && ::GetGUIThreadInfo(thread, &info) && info.hwndActive;
	}
}
