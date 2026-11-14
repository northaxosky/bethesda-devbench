#include "Adapter.h"

#include "ConsoleBackend.h"
#include "GameBackend.h"
#include "InspectBackend.h"
#include "Lifecycle.h"
#include "Runtime.h"
#include "WindowFocus.h"
#include "camera/CameraBackend.h"
#include "capture/CaptureBackend.h"
#include "gfx/GfxBackend.h"
#include "input/InputBackend.h"
#include "menu/MenuBackend.h"
#include "papyrus/PapyrusBackend.h"
#include "recording/RecordingBackend.h"
#include "rest/RestBackend.h"

namespace dvb::fallout4
{
	HostAdapter MakeHostAdapter()
	{
		auto profile = Fallout4Profile();
		auto inspect = MakeInspectBackend();
		const std::function<float()> timeScale = [] { return RE::BSTimer::QGlobalTimeMultiplier(); };
		// Patches the engine only when the host starts.
		const std::function<InputBinding()> input =
			[names = std::pair{ profile.displayName, profile.extenderName }] {
				auto binding = MakeInputBinding();
				binding.backend.gameName = names.first;
				binding.backend.extenderName = names.second;
				return binding;
			};
		auto menu = MakeMenuBackend();
		menu.gameName = profile.displayName;
		menu.contextFreeOpenMenus = profile.contextFreeMenus;
		auto gfx = MakeGfxBackend();
		tools::gfx::ApplyGameProfile(gfx, profile);
		auto recording = MakeRecordingBackend();
		recording.gameId = profile.id;
		recording.gameName = profile.displayName;
		recording.compatibleGameIds = profile.recordingGameIds;
		recording.compatibleRuntimeVariants =
			profile.recordingRuntimeCompatibility;
		recording.recordedOnVR = profile.vr;

		return HostAdapter{
			.profile = std::move(profile),
			.console = [](EventBus& a_events) {
				auto lifetime =
					std::make_shared<ConsoleBackendLifetime>(a_events);
				return ConsoleBinding{
					.backend = lifetime->Backend(),
					.lifetime = std::move(lifetime),
				};
			},
			.game = MakeGameBackend(),
			.inspect = inspect,
			.input = input,
			.menu = std::move(menu),
			.gfx = std::move(gfx),
			.camera = MakeCameraBackend(),
			.papyrus = papyrus::MakePapyrusBackend(),
			.capture = capture::MakeCaptureBackend(inspect.scene),
			.recording = std::move(recording),
			.rest = MakeRestBackend(),
			.restOperations = MakeRestOperationCoordinator(),
			.initializeLifecycle =
				[](EventBus& a_events) { Lifecycle::Initialize(a_events); },
			.resetLifecycle = &Lifecycle::Reset,
			.ready = [] {
				const auto state = Lifecycle::GetSnapshot();
				return state.gameDataReady && state.gameLoaded &&
				       !state.inMainMenu && !state.inLoadingMenu &&
				       !state.loadInProgress &&
				       state.postLoadSucceeded != false;
			},
			.openMenus = [] { return Lifecycle::GetSnapshot().openMenus; },
			.timeScale = timeScale,
			.onStarted =
				[](ToolRegistry&, EventBus&, const Config& a_config) {
					WindowFocus::Configure(a_config);
				},
		};
	}

	int CurrentFrame()
	{
		// AE 1.11.240, Fallout4.exe SHA-256
		// FDCEF37AC1230AF6D0B0050EB2142B139EF3A867B37B9211FB6EDFCC646072F8:
		// Main::Update increments this dword once per active update.
		static const auto counter = []() noexcept -> std::uint32_t* {
			try
			{
				if (!IsSupportedRuntime())
					return nullptr;
				static REL::Relocation<std::uint32_t*> value{
					REL::ID(2664106)
				};
				REX::INFO(
					"devbench: using Fallout 4 main-update generation as frame "
					"source (Address Library ID 2664106)");
				return value.get();
			}
			catch (const std::exception& a_error)
			{
				REX::ERROR(
					"devbench: frame source discovery failed: {}",
					a_error.what());
				return nullptr;
			}
			catch (...)
			{
				REX::ERROR(
					"devbench: frame source discovery failed with an unknown "
					"exception");
				return nullptr;
			}
		}();
		if (!counter)
			return -1;
		const auto value = std::atomic_ref<std::uint32_t>(*counter).load(
			std::memory_order_relaxed);
		return std::bit_cast<std::int32_t>(value);
	}
}
