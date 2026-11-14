#pragma once

#include "KeyboardInputState.h"
#include "ToolRegistry.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace dvb
{
	class EventBus;
}

namespace dvb::tools::input
{
	inline constexpr int         kKeyboardContractVersion = 1;
	inline constexpr int         kDefaultTapMs = 50;
	inline constexpr int         kDefaultMaxHoldMs = 5000;
	inline constexpr int         kMaximumMaxHoldMs = 60000;
	inline constexpr std::size_t kMaximumHeldKeys = 8;
	inline constexpr std::size_t kMaximumSequenceEvents = 128;
	inline constexpr int         kMaximumSequenceMs = 30000;

	enum class DispatchStatus
	{
		kApplied,
		kUnknown,
		kCancelled,
		kPhysicalConflict,
		kQueueFull,
		kUnavailable,
		kFailed
	};

	class DispatchGate
	{
	public:
		bool TryBegin() noexcept;
		bool Cancel() noexcept;
		void Finish() noexcept;

	private:
		enum class State : std::uint8_t
		{
			kQueued,
			kRunning,
			kCancelled,
			kFinished
		};
		std::atomic<State> state_{ State::kQueued };
	};

	struct DispatchResult
	{
		DispatchStatus status = DispatchStatus::kFailed;
		int            frame = -1;
		bool           physicalKeyDown = false;
		std::string    message;
	};

	struct ButtonCommand
	{
		KeyboardKey                         key;
		bool                                down = false;
		float                               heldSecs = 0.0F;
		std::shared_ptr<DispatchGate>       gate;
		std::function<void(DispatchResult)> complete;
	};

	struct DispatchSubmission
	{
		bool                          pending = false;
		std::optional<DispatchResult> result;
	};

	// Menu-cursor space, i.e. the game window's client pixels.
	struct PointerPosition
	{
		double x = 0.0;
		double y = 0.0;
	};

	struct InputBackend
	{
		std::string                                      gameName = "Fallout 4";
		std::string                                      extenderName = "F4SE";
		std::string                                      injection;
		bool                                             available = false;
		std::function<DispatchSubmission(ButtonCommand)> dispatch;

		// Engine button for a key code; empty means the key cannot be injected.
		// Unset keeps the scan code as the engine id.
		std::function<std::optional<EngineButton>(std::uint16_t)> engineButton;

		std::optional<EngineButton> EngineButtonFor(std::uint16_t a_code) const
		{
			return engineButton ? engineButton(a_code) : EngineButtonOf(a_code);
		}

		// Optional pointer for device='mouse'; buttons use dispatch.
		std::function<json()>                            pointerStatus;
		std::function<json(PointerPosition)>             pointerMove;

		// Optional adapter-owned device family (for example Skyrim VR's atomic
		// tracked-set provider). The shared input tool remains the only public
		// dispatcher; native adapters contribute capabilities and handling here.
		std::vector<std::string>                         nativeDevices;
		std::function<json()>                            nativeCapabilities;
		std::function<json(
			const json&, const ToolContext&)>            handleNative;
		std::function<void(EventBus&)>                   attachActivity;
		std::function<void(bool)>                        setNativeReady;
		std::function<void(std::string)>                 releaseNativeForLifecycle;
		std::function<void()>                            shutdownNative;
	};

	class InputService final : public std::enable_shared_from_this<InputService>
	{
	public:
		InputService(EventBus& a_events, bool a_allowControlActions, InputBackend a_backend);
		~InputService();

		InputService(const InputService&) = delete;
		InputService& operator=(const InputService&) = delete;

		json Handle(const json& a_args, const ToolContext& a_context);
		void SetReady(bool a_ready) noexcept;
		void ReleaseForLifecycle(std::string a_reason) noexcept;
		void Shutdown() noexcept;

	private:
		json HandleMouse(
			const std::string& a_action, const json& a_args, const ToolContext& a_context);

		struct State;
		std::shared_ptr<State> state_;
	};

	ToolDescriptor BuildInputDescriptor(const InputBackend* a_backend = nullptr);

	// The returned service is the lifetime root. Store it after Server so its destructor
	// runs before the registry/EventBus, and call Shutdown before Server teardown.
	std::shared_ptr<InputService> RegisterInputTool(
		ToolRegistry& a_registry, EventBus& a_events, bool a_allowControlActions,
		InputBackend a_backend);
}
