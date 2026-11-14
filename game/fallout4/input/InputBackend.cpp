#include "InputBackend.h"

#include "GameState.h"
#include "MainThread.h"
#include "game/fallout4/Runtime.h"
#include "game/fallout4/input/InputPollHook.h"
#include "game/fallout4/input/MousePointer.h"

#include <atomic>
#include <cstddef>
#include <mutex>

namespace dvb::fallout4
{
	namespace
	{
		using tools::input::ButtonCommand;
		using tools::input::DispatchResult;
		using tools::input::DispatchStatus;
		using tools::input::DispatchSubmission;

		constexpr std::size_t kKeyboardCurrentStateOffset = 0x70;
		constexpr std::size_t kQueueTailOffset = 0x1488;
		constexpr std::size_t kQueueGenerationOffset = 0x1490;

		// AE 1.11.240, Fallout4.exe SHA-256
		// FDCEF37AC1230AF6D0B0050EB2142B139EF3A867B37B9211FB6EDFCC646072F8:
		// - ID 4801677 / RVA 0x3273AE0 is a BSInputEventQueue* global. The queue
		//   constructor (ID 2268399 / RVA 0x1672A30) writes rcx into that slot.
		// - ID 2268423 / RVA 0x1673C00 is AddButtonEvent(queue, device, deviceID,
		//   idCode, value, heldSecs), the producer BSInputDevice::CreateButtonEvent
		//   (RVA 0x1675FE0) calls. It takes a 0x40 ButtonEvent from the queue's
		//   30-entry pool, fills +08/+0C/+30/+38/+3C, then calls ID 2268431 /
		//   RVA 0x1674610, which links it through InputEvent::next at +18 (tail at
		//   queue+0x1488), stamps timeCode +20 with the generation, increments the
		//   generation at +0x1490 and resolves the user event through ControlMap
		//   (RVA 0x166F3B0), all under the queue lock.
		// - Receivers read events whose timeCode is not older than their last pass:
		//   StartInputProcessing (RVA 0x1673AE0) from Main::OnIdle_PollControls
		//   (ID 2228927 / RVA 0xC34EB0) right after PollInputDevices (ID 2268382 /
		//   RVA 0x1672540, called with the real-time delta in xmm1).
		// The poll hook calls the producer on the thread and at the point the
		// engine's own devices do, never allocating or linking events itself.
		using AddButtonEvent_t =
			void(void*, std::int32_t, std::int32_t, std::uint32_t, float, float);

		// Poll ID 2268454 diffs the key bytes at +0x70; read only, never fake them.
		bool PhysicalKeyDown(const RE::BSInputDevice* a_device, std::uint16_t a_scancode)
		{
			return *(reinterpret_cast<const std::uint8_t*>(a_device) +
					   kKeyboardCurrentStateOffset + a_scancode) != 0;
		}

		void* InputQueue()
		{
			static REL::Relocation<void**> queueGlobal{ REL::ID(4801677) };
			return *queueGlobal;
		}

		RE::BSInputDevice* DeviceFor(tools::input::EngineDevice a_device)
		{
			const auto devices = RE::BSInputDeviceManager::GetSingleton();
			return devices ? devices->devices[std::to_underlying(
								 a_device == tools::input::EngineDevice::kMouse ?
									 RE::INPUT_DEVICE::kMouse :
									 RE::INPUT_DEVICE::kKeyboard)] :
			                 nullptr;
		}

		// AddButtonEvent returns nothing; only the generation bump proves success.
		bool AppendButton(
			void* a_queue, const RE::BSInputDevice& a_device, std::int32_t a_id, float a_value,
			float a_heldSecs)
		{
			static REL::Relocation<AddButtonEvent_t> addButton{ REL::ID(2268423) };
			auto& generation = *reinterpret_cast<std::uint32_t*>(
				static_cast<std::byte*>(a_queue) + kQueueGenerationOffset);
			const auto before = std::atomic_ref<std::uint32_t>(generation).load(std::memory_order_acquire);
			addButton(a_queue, static_cast<std::int32_t>(a_device.deviceType.get()), a_device.deviceID,
				static_cast<std::uint32_t>(a_id), a_value, a_heldSecs);
			return std::atomic_ref<std::uint32_t>(generation).load(std::memory_order_acquire) != before;
		}

		// The engine resolves the user event as it queues; show what it chose.
		void LogEdge(void* a_queue, std::int32_t a_id, bool a_press)
		{
			const auto* tail = *reinterpret_cast<const RE::ButtonEvent* const*>(
				static_cast<const std::byte*>(a_queue) + kQueueTailOffset);
			if (!tail || static_cast<std::int32_t>(tail->QIDCode()) != a_id)
				return;
			REX::INFO("devbench: synthetic {} of button {} queued with user event '{}'{}",
				a_press ? "press" : "release", a_id, tail->QRawUserEvent().c_str(),
				tail->QDisabled() ? " (disabled)" : "");
		}

		// Synthetic buttons shared by dispatch tasks and the engine's poll hook.
		class Injection
		{
		public:
			Injection() :
				m_hook([this](float a_deltaSecs) { OnPoll(a_deltaSecs); })
			{}

			bool Installed() const noexcept { return m_hook.Installed(); }

			void Press(std::uint16_t a_code)
			{
				const std::lock_guard lock{ m_mutex };
				m_buttons.Press(a_code);
			}

			void Release(std::uint16_t a_code)
			{
				const std::lock_guard lock{ m_mutex };
				m_buttons.Release(a_code);
			}

		private:
			// Runs after every engine poll, on the thread that polled.
			void OnPoll(float a_deltaSecs)
			{
				std::vector<tools::input::InjectedEvent> events;
				{
					const std::lock_guard lock{ m_mutex };
					if (m_buttons.Empty())
						return;
					events = m_buttons.Poll(a_deltaSecs);
				}
				const auto queue = InputQueue();
				if (!queue)
					return;
				for (const auto& event : events)
				{
					const auto button = tools::input::EngineButtonOf(event.code);
					const auto device = DeviceFor(button.device);
					// A physical key sends its own events; do not double or contradict them.
					if (!device || (button.device == tools::input::EngineDevice::kKeyboard &&
									   PhysicalKeyDown(device, event.code)))
						continue;
					if (!AppendButton(queue, *device, button.id, event.value, event.heldSecs))
					{
						REX::WARN("devbench: input event pool full; dropped button {}", button.id);
						continue;
					}
					if (event.value == 0.0F || event.heldSecs == 0.0F)
						LogEdge(queue, button.id, event.value != 0.0F);
				}
			}

			std::mutex                    m_mutex;
			tools::input::InjectedButtons m_buttons;
			InputPollHook                 m_hook;
		};

		DispatchResult ApplyButton(Injection& a_injection, const ButtonCommand& a_command)
		{
			if (!a_command.gate || !a_command.gate->TryBegin())
			{
				return {
					DispatchStatus::kCancelled, -1, false,
					"keyboard command was cancelled before native dispatch"
				};
			}

			struct FinishGate
			{
				std::shared_ptr<tools::input::DispatchGate> gate;
				~FinishGate() { gate->Finish(); }
			} finish{ a_command.gate };

			if (!IsSupportedRuntime())
			{
				return {
					DispatchStatus::kUnavailable, -1, false,
					"native keyboard input is unavailable outside Fallout 4 AE 1.11.240"
				};
			}

			if (!a_injection.Installed())
			{
				return {
					DispatchStatus::kUnavailable, -1, false,
					"Fallout 4 input poll hooks are not installed"
				};
			}

			if (!RE::BSInputDeviceManager::GetSingleton())
			{
				return {
					DispatchStatus::kUnavailable, -1, false,
					"Fallout 4 BSInputDeviceManager is unavailable"
				};
			}
			const auto button = tools::input::EngineButtonOf(a_command.key.scancode);
			const bool mouse = button.device == tools::input::EngineDevice::kMouse;
			const auto device = DeviceFor(button.device);
			if (!device)
			{
				return {
					DispatchStatus::kUnavailable, -1, false,
					mouse ? "Fallout 4 mouse device is unavailable" :
							"Fallout 4 keyboard device is unavailable"
				};
			}

			// A mouse button has no such byte table and is never checked.
			const bool physicalDown = !mouse && PhysicalKeyDown(device, a_command.key.scancode);
			if (a_command.down && physicalDown)
			{
				return {
					DispatchStatus::kPhysicalConflict, game::CurrentFrame(), true,
					std::format(
						"physical key '{}' is already down; synthetic down was not injected",
						a_command.key.name)
				};
			}
			if (!a_command.down && physicalDown)
			{
				// A physical press took over a synthetic hold. Do not inject an up that
				// would contradict the hardware state; the physical release will emit it.
				a_injection.Release(a_command.key.scancode);
				return {
					DispatchStatus::kApplied, game::CurrentFrame(), true,
					"synthetic lease released without injecting up because the physical key is down"
				};
			}

			// The next engine poll emits the edge, then repeats while held.
			if (a_command.down)
				a_injection.Press(a_command.key.scancode);
			else
				a_injection.Release(a_command.key.scancode);
			return { DispatchStatus::kApplied, game::CurrentFrame(), false, {} };
		}

		DispatchSubmission DispatchButton(Injection& a_injection, ButtonCommand a_command)
		{
			const auto completion = a_command.complete;
			try
			{
				const auto value = MainThread::RunAndWait(
					[&a_injection, command = std::move(a_command)]() mutable -> json {
						DispatchResult result;
						try
						{
							result = ApplyButton(a_injection, command);
						}
						catch (const std::exception& a_exception)
						{
							result = { DispatchStatus::kFailed, -1, false,
								std::format("native keyboard dispatch failed: {}", a_exception.what()) };
						}
						catch (...)
						{
							result = { DispatchStatus::kFailed, -1, false,
								"native keyboard dispatch failed with an unknown exception" };
						}
						if (command.complete)
							command.complete(result);
						return json{
							{ "status", static_cast<int>(result.status) },
							{ "frame", result.frame },
							{ "physicalKeyDown", result.physicalKeyDown },
							{ "message", result.message },
						};
					},
					std::chrono::milliseconds(1000));

				return {
					false,
					DispatchResult{
						static_cast<DispatchStatus>(value.value("status",
							static_cast<int>(DispatchStatus::kFailed))),
						value.value("frame", -1),
						value.value("physicalKeyDown", false),
						value.value("message", std::string{}),
					},
				};
			}
			catch (const ToolError& a_error)
			{
				if (a_error.code == 504)
					return { true, std::nullopt };
				DispatchResult result{
					a_error.code == 503 ? DispatchStatus::kUnavailable : DispatchStatus::kFailed,
					-1, false, a_error.what()
				};
				if (completion)
					completion(result);
				return { false, result };
			}
			catch (const std::exception& a_exception)
			{
				DispatchResult result{ DispatchStatus::kFailed, -1, false,
					std::format("could not queue native keyboard dispatch: {}", a_exception.what()) };
				if (completion)
					completion(result);
				return { false, result };
			}
		}
	}

	tools::input::InputBackend MakeInputBackend()
	{
		// The engine's poll hooks live as long as the backend's dispatcher.
		const auto injection = std::make_shared<Injection>();
		return tools::input::InputBackend{
			.injection = "Fallout4.BSInputEventQueue",
			.available = true,
			.dispatch = [injection](ButtonCommand a_command) {
				return DispatchButton(*injection, std::move(a_command));
			},
			.pointerStatus = &MousePointerStatus,
			.pointerMove = &MoveMousePointer,
		};
	}
}
