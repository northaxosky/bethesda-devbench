#include "InputPollHook.h"

#include "game/fallout4/Runtime.h"

namespace dvb::fallout4
{
	namespace
	{
		const REL::ID kOnIdle{ 2228917 };
		const REL::ID kOnIdlePollControls{ 2228927 };
		const REL::ID kPollInputDevices{ 2268382 };

		// AE 1.11.240 and NG share ids and bytes at both sites; OG was not read.
		// Main::OnIdle_PollControls polls for gameplay on a job thread.
		const CallSite kPollForGameplay{ kOnIdlePollControls, { 0, 0x13, 0x13 }, kPollInputDevices, true };
		// Main::OnIdle polls itself while a menu pauses the game.
		const CallSite kPollForMenus{ kOnIdle, { 0, 0x8E5, 0x8E5 }, kPollInputDevices, true };
	}

	template <CallHook<InputPollHook::PollFn> InputPollHook::*Site>
	void InputPollHook::OnPoll(RE::BSInputDeviceManager* a_devices, float a_deltaSecs)
	{
		auto* active = s_active.load();
		(active->*Site)(a_devices, a_deltaSecs);
		try
		{
			active->m_afterPoll(a_deltaSecs);
		}
		catch (...)
		{}
	}

	InputPollHook::InputPollHook(std::function<void(float)> a_afterPoll) :
		m_afterPoll(std::move(a_afterPoll))
	{
		if (!IsSupportedRuntime())
			return;
		s_active.store(this);
		m_installed =
			m_gameplay.Install("devbench input poll", kPollForGameplay, &OnPoll<&InputPollHook::m_gameplay>) &&
			m_menus.Install("devbench menu input poll", kPollForMenus, &OnPoll<&InputPollHook::m_menus>);
		if (!m_installed)
		{
			m_menus.Disable();
			m_gameplay.Disable();
			REX::WARN("{}", "devbench: input poll hooks unavailable; synthetic input is refused");
		}
	}

	InputPollHook::~InputPollHook()
	{
		m_menus.Disable();
		m_gameplay.Disable();
		auto* self = this;
		s_active.compare_exchange_strong(self, nullptr);
	}
}
