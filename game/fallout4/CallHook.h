#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>

namespace dvb::fallout4
{
	struct CallSite
	{
		REL::ID                       function;  // contains the call
		std::array<std::ptrdiff_t, 3> offset;    // OG, NG, AE; 0 = no site
		REL::ID                       callee;
		bool                          chainable;  // may wrap a foreign hook
	};

	enum class SiteState
	{
		kExpected,
		kForeignHook,
		kChanged,
	};

	// A call into a stub outside the game's code is another plugin's hook.
	inline SiteState InspectCallSite(std::uintptr_t a_site, std::uintptr_t a_target)
	{
		const auto* bytes = reinterpret_cast<const std::uint8_t*>(a_site);
		if (bytes[0] != 0xE8)
			return SiteState::kChanged;
		std::int32_t displacement;
		std::memcpy(&displacement, bytes + 1, sizeof(displacement));
		const auto destination = a_site + 5 + displacement;
		if (destination == a_target)
			return SiteState::kExpected;
		const auto text = REX::FModule::GetExecutingModule().GetSection(".text");
		const bool inGame = destination >= text.GetAddress() &&
		                    destination < text.GetAddress() + text.GetSize();
		return inGame ? SiteState::kChanged : SiteState::kForeignHook;
	}

	template <class>
	class CallHook;

	// Patches a call site that calls the expected function or a hook on it.
	template <class R, class... T>
	class CallHook<R(T...)>
	{
	public:
		CallHook() = default;
		CallHook(const CallHook&) = delete;
		CallHook& operator=(const CallHook&) = delete;

		~CallHook() { Disable(); }

		void Disable()
		{
			if (m_hook && m_hook->GetEnabled())
				m_hook->Disable();
		}

		bool Install(const char* a_name, const CallSite& a_site, R (*a_function)(T...))
		{
			const auto offset = a_site.offset[static_cast<std::size_t>(REX::FModule::GetRuntimeIndex())];
			if (!offset)
				return false;
			const auto address = a_site.function.address() + offset;
			switch (InspectCallSite(address, a_site.callee.address()))
			{
			case SiteState::kChanged:
				REX::WARN("devbench: {}: call site bytes differ, not patched", a_name);
				return false;
			case SiteState::kForeignHook:
				if (!a_site.chainable)
				{
					REX::WARN("devbench: {}: another plugin's hook, not patched", a_name);
					return false;
				}
				REX::INFO("devbench: {}: chaining onto another plugin's hook", a_name);
				break;
			case SiteState::kExpected:
				break;
			}
			m_hook.emplace(a_name, a_site.function, offset, a_function);
			if (!m_hook->Init() || !m_hook->Enable())
			{
				m_hook.reset();
				return false;
			}
			return true;
		}

		R operator()(T... a_args) const { return (*m_hook)(a_args...); }

	private:
		std::optional<REL::THook<R(T...)>> m_hook;
	};
}
