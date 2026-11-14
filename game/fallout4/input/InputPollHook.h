#pragma once

#include "game/fallout4/CallHook.h"

#include <atomic>
#include <functional>

namespace dvb::fallout4
{
	// Runs a callback right after each engine input poll that feeds gameplay or
	// menus, on the polling thread and before the queue's receivers run.
	class InputPollHook
	{
	public:
		using PollFn = void(RE::BSInputDeviceManager*, float);

		// a_afterPoll receives the engine's poll delta in seconds; it must not throw.
		explicit InputPollHook(std::function<void(float)> a_afterPoll);
		~InputPollHook();

		InputPollHook(const InputPollHook&) = delete;
		InputPollHook& operator=(const InputPollHook&) = delete;

		// Both poll sites are patched; one alone would drop gameplay or menu input.
		[[nodiscard]] bool Installed() const noexcept { return m_installed; }

	private:
		// Each site forwards to its own original, which may be another hook.
		template <CallHook<PollFn> InputPollHook::*Site>
		static void OnPoll(RE::BSInputDeviceManager* a_devices, float a_deltaSecs);

		std::function<void(float)> m_afterPoll;
		CallHook<PollFn>           m_gameplay;
		CallHook<PollFn>           m_menus;
		bool                       m_installed = false;

		static inline std::atomic<InputPollHook*> s_active{ nullptr };
	};
}
