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

	// A code below kMouseCodeBase is a DirectInput scan code on the keyboard device; from
	// kMouseCodeBase to kMouseCodeLast it is a mouse button, code - kMouseCodeBase being the
	// engine's mouse button id (left 0, right 1, middle 2).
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
