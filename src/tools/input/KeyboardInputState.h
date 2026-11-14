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

	// Held buttons the engine only acts on while a held event arrives each
	// frame, as a physical key sends. The press itself stays a one-off event
	// at 0 held seconds, so edge handlers (sprint, clicks) still see one edge.
	class HeldButtonRepeats
	{
	public:
		struct Repeat
		{
			std::uint16_t code = 0;
			// Game seconds since the press; never 0, which would read as a press.
			float         heldSecs = 0.0F;
		};

		void Press(std::uint16_t a_code, double a_wallMs, int a_frame);
		void Release(std::uint16_t a_code);

		// Each button owes at most one repeat per frame, never in the press frame.
		// Held time grows by wall time at a_timeScale, the engine's own clock.
		[[nodiscard]] std::vector<Repeat> Due(double a_wallMs, int a_frame, float a_timeScale);

		[[nodiscard]] bool Empty() const noexcept { return m_held.empty(); }

	private:
		struct Held
		{
			std::uint16_t code = 0;
			double        heldSecs = 0.0;
			double        lastWallMs = 0.0;
			int           lastFrame = -1;
		};

		std::vector<Held> m_held;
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
