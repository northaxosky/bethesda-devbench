#include "InputBackend.h"

#include "GameState.h"
#include "MainThread.h"
#include "game/fallout4/FrameTasks.h"
#include "game/fallout4/Runtime.h"
#include "game/fallout4/input/MousePointer.h"

#include <atomic>
#include <chrono>
#include <cstddef>

namespace dvb::fallout4
{
	namespace
	{
		using tools::input::ButtonCommand;
		using tools::input::DispatchResult;
		using tools::input::DispatchStatus;
		using tools::input::DispatchSubmission;

		constexpr std::size_t kKeyboardCurrentStateOffset = 0x70;
		constexpr std::size_t kQueueGenerationOffset = 0x1490;

		// AE 1.11.240, Fallout4.exe SHA-256
		// FDCEF37AC1230AF6D0B0050EB2142B139EF3A867B37B9211FB6EDFCC646072F8:
		// - ID 4801677 / RVA 0x3273AE0 is a BSInputEventQueue* global. The queue
		//   constructor (ID 2268399 / RVA 0x1672A30) writes rcx into that slot.
		// - ID 2268423 / RVA 0x1673C00 is AddButtonEvent(queue, device, deviceID,
		//   idCode, value, heldSecs). It takes a 0x40 ButtonEvent from the queue's
		//   preconstructed 30-entry pool, fills +08/+0C/+30/+38/+3C, then calls
		//   ID 2268431 / RVA 0x1674610.
		// - the append routine links through InputEvent::next at +18 and increments
		//   the queue generation at +0x1490 while holding the queue lock.
		// These source-confidence bindings intentionally call the producer instead of
		// allocating an event, appending blindly, or invoking receivers manually.
		using AddButtonEvent_t =
			void(void*, std::int32_t, std::int32_t, std::uint32_t, float, float);

		// Both run on the main thread only: dispatch tasks and the frame task.
		tools::input::HeldButtonRepeats g_repeats;
		std::shared_ptr<void>           g_repeatTask;

		double WallNowMs()
		{
			return std::chrono::duration<double, std::milli>(
					   std::chrono::steady_clock::now().time_since_epoch())
			    .count();
		}

		// Keyboard poll ID 2268454 / RVA 0x1674FE0 compares the 256-byte current
		// state at BSInputDevice+0x70 with the previous state at +0x170. Its helper
		// (ID 2268476 / RVA 0x1675FE0) emits value 1/0 and accumulated held seconds.
		// Read that byte only; never overwrite hardware state to manufacture input.
		bool PhysicalKeyDown(const RE::BSInputDevice* a_device, std::uint16_t a_scancode)
		{
			return *(reinterpret_cast<const std::uint8_t*>(a_device) +
					   kKeyboardCurrentStateOffset + a_scancode) != 0;
		}

		// AddButtonEvent has no return value. Its proven success acknowledgement is
		// the append routine's wrapping 32-bit generation increment. A full pool with
		// no recyclable queued ButtonEvent returns without changing the generation.
		enum class Append
		{
			kAppended,
			kPoolFull,
			kRaced,
		};

		Append AppendButton(
			void* a_queue, const RE::BSInputDevice& a_device, std::int32_t a_id, float a_value,
			float a_heldSecs)
		{
			static REL::Relocation<AddButtonEvent_t> addButton{ REL::ID(2268423) };
			auto& generation = *reinterpret_cast<std::uint32_t*>(
				static_cast<std::byte*>(a_queue) + kQueueGenerationOffset);
			const auto before = std::atomic_ref<std::uint32_t>(generation).load(std::memory_order_acquire);
			addButton(a_queue, static_cast<std::int32_t>(a_device.deviceType.get()), a_device.deviceID,
				static_cast<std::uint32_t>(a_id), a_value, a_heldSecs);
			const auto after = std::atomic_ref<std::uint32_t>(generation).load(std::memory_order_acquire);
			if (after == before)
				return Append::kPoolFull;
			return after == before + 1U ? Append::kAppended : Append::kRaced;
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

		// Movement and other hold handlers act on the events of the current
		// frame only, as a held physical key sends one per poll. The engine
		// delivers whatever was queued since its last input pass, so queuing
		// from a frame task reaches the next pass in order.
		bool RepeatHeldButtons()
		{
			if (g_repeats.Empty())
			{
				g_repeatTask.reset();
				return false;
			}
			const auto queue = InputQueue();
			if (!queue || !IsSupportedRuntime())
				return true;
			for (const auto& repeat :
				g_repeats.Due(WallNowMs(), game::CurrentFrame(), RE::BSTimer::QGlobalTimeMultiplier()))
			{
				const auto button = tools::input::EngineButtonOf(repeat.code);
				const auto device = DeviceFor(button.device);
				// A physical key sends its own held events; do not double them.
				if (!device || (button.device == tools::input::EngineDevice::kKeyboard &&
								   PhysicalKeyDown(device, repeat.code)))
					continue;
				AppendButton(queue, *device, button.id, 1.0F, repeat.heldSecs);
			}
			return true;
		}

		void TrackHold(const ButtonCommand& a_command)
		{
			if (a_command.down)
			{
				g_repeats.Press(a_command.key.scancode, WallNowMs(), game::CurrentFrame());
				if (!g_repeatTask)
					g_repeatTask = FrameTasks::Subscribe(&RepeatHeldButtons);
			}
			else
			{
				g_repeats.Release(a_command.key.scancode);
				if (g_repeats.Empty())
					g_repeatTask.reset();
			}
		}

		DispatchResult ApplyButton(const ButtonCommand& a_command)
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
				TrackHold(a_command);
				return {
					DispatchStatus::kApplied, game::CurrentFrame(), true,
					"synthetic lease released without injecting up because the physical key is down"
				};
			}

			auto* queue = InputQueue();
			if (!queue)
			{
				return {
					DispatchStatus::kUnavailable, -1, false,
					"Fallout 4 BSInputEventQueue is unavailable"
				};
			}

			const auto appended = AppendButton(
				queue, *device, button.id, a_command.down ? 1.0F : 0.0F,
				a_command.down ? 0.0F : a_command.heldSecs);
			if (appended == Append::kPoolFull)
			{
				return {
					DispatchStatus::kQueueFull, game::CurrentFrame(), false,
					"Fallout 4 button event pool is full; native dispatch was not appended"
				};
			}
			if (appended == Append::kRaced)
			{
				// Do not retry an uncertain mutation: another producer changed the
				// generation during the observation window, so our event may already be
				// present. Preserve/retire the lease as if applied and surface uncertainty.
				TrackHold(a_command);
				return {
					DispatchStatus::kUnknown, game::CurrentFrame(), false,
					"Fallout 4 input queue changed concurrently; native dispatch outcome "
					"is uncertain and will not be retried"
				};
			}

			TrackHold(a_command);
			return { DispatchStatus::kApplied, game::CurrentFrame(), false, {} };
		}

		DispatchSubmission DispatchButton(ButtonCommand a_command)
		{
			const auto completion = a_command.complete;
			try
			{
				const auto value = MainThread::RunAndWait(
					[command = std::move(a_command)]() mutable -> json {
						DispatchResult result;
						try
						{
							result = ApplyButton(command);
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
		return tools::input::InputBackend{
			.injection = "Fallout4.BSInputEventQueue",
			.available = true,
			.dispatch = &DispatchButton,
			.pointerStatus = &MousePointerStatus,
			.pointerMove = &MoveMousePointer,
		};
	}
}
