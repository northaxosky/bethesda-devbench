#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dvb::tools::input
{
	// Bethesda's PC keyboard devices report DirectInput scan codes.
	struct KeyboardKey
	{
		std::uint16_t scancode = 0;
		std::string   name;
	};

	std::optional<KeyboardKey>      ResolveKeyboardKey(std::string_view a_name);
	std::optional<KeyboardKey>      ResolveKeyboardKey(int a_scancode);
	const std::vector<KeyboardKey>& KeyboardKeyCatalog();

	// Codes from kMouseCodeBase up are mouse buttons; offset is the engine id.
	inline constexpr std::uint16_t kMouseCodeBase = 0x100;
	inline constexpr std::uint16_t kMouseCodeLast = 0x102;

	enum class EngineDevice
	{
		kKeyboard,
		kMouse,
	};

	// The button event the engine sees for a key code.
	struct EngineButton
	{
		EngineDevice device = EngineDevice::kKeyboard;
		std::int32_t id = 0;
	};

	EngineButton EngineButtonOf(std::uint16_t a_code);
	// "directInputScanCode" or "mouseButton".
	const char* CodeDomainOf(std::uint16_t a_code);
	const char* EngineDeviceName(EngineDevice a_device);

	// One button event the engine's poll emits for a synthetic key.
	struct InjectedEvent
	{
		std::uint16_t code = 0;
		float         value = 0.0F;
		// Never 0 after the press, which would read as a press.
		float         heldSecs = 0.0F;
	};

	// A synthetic key as a physical one reaches the engine: a press at 0 secs,
	// a repeat per poll (handlers act on the current poll's events only), then a
	// release carrying the held time. Not thread-safe.
	class InjectedButtons
	{
	public:
		void Press(std::uint16_t a_code);
		// Takes effect once the press has been emitted by a poll.
		void Release(std::uint16_t a_code);

		// One engine poll; a_deltaSecs is the engine's own poll delta.
		[[nodiscard]] std::vector<InjectedEvent> Poll(float a_deltaSecs);

		[[nodiscard]] bool Empty() const noexcept { return m_buttons.empty(); }

	private:
		enum class Phase
		{
			kPress,
			kHeld,
			kRelease,
		};

		struct Button
		{
			std::uint16_t code = 0;
			Phase         phase = Phase::kPress;
			bool          releaseQueued = false;
			float         heldSecs = 0.0F;
		};

		std::vector<Button> m_buttons;
	};

	struct KeyboardLease
	{
		KeyboardKey   key;
		std::string   owner;
		std::uint64_t generation = 0;
		std::int64_t  pressedAtMs = 0;
		std::int64_t  expiresAtMs = 0;
	};

	enum class KeyboardAcquireStatus
	{
		kAcquired,
		kAlreadyOwned,
		kConflict
	};

	struct KeyboardAcquireResult
	{
		KeyboardAcquireStatus status = KeyboardAcquireStatus::kConflict;
		KeyboardLease         lease;
	};

	// Pure ownership state. Native dispatch and synchronization live in InputService.
	class KeyboardLeaseTable
	{
	public:
		KeyboardAcquireResult Acquire(KeyboardKey a_key, std::string a_owner,
			std::int64_t a_nowMs, std::int64_t a_maxHoldMs);

		std::optional<KeyboardLease> Find(std::uint16_t a_scancode) const;
		std::optional<KeyboardLease> Remove(std::uint16_t a_scancode,
			std::string_view a_owner, bool a_force = false);
		std::optional<KeyboardLease> RemoveExact(
			std::uint16_t a_scancode, std::uint64_t a_generation);
		std::vector<KeyboardLease> Snapshot() const;
		std::vector<KeyboardLease> Expired(std::int64_t a_nowMs) const;
		std::size_t                Size() const noexcept { return leases_.size(); }

	private:
		std::vector<KeyboardLease> leases_;
		std::uint64_t              nextGeneration_ = 1;
	};
}
