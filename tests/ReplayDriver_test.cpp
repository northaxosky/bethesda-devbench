#include "test_framework.h"

#include "tools/scenario/ScenarioTool.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

using dvb::EventBus;
using dvb::json;
using dvb::ToolContext;
using dvb::ToolRegistry;
using dvb::tools::recording::Pose;
using dvb::tools::recording::PoseApply;
using dvb::tools::scenario::ScenarioConfig;
using dvb::tools::scenario::ScenarioService;

namespace
{
	using namespace std::chrono_literals;

	// Stands in for the engine: a thread that ticks the subscribed hook like a game loop.
	class FakeEngine
	{
	public:
		FakeEngine()
		{
			backend.onFrame = [this](std::function<bool()> a_tick) {
				{
					std::lock_guard lock(mutex);
					tick = std::move(a_tick);
				}
				subscribed = true;
				return std::shared_ptr<void>(
					new int(0), [this](void* a_p) {
						{
							std::lock_guard lock(mutex);
							tick = nullptr;
						}
						subscribed = false;
						delete static_cast<int*>(a_p);
					});
			};
			backend.applyPose = [this](const Pose& a_pose) {
				std::lock_guard lock(mutex);
				poses.push_back(a_pose);
				return PoseApply::kApplied;
			};
			frames = std::thread([this] {
				while (!stop)
				{
					std::function<bool()> current;
					{
						std::lock_guard lock(mutex);
						current = tick;
					}
					if (current && !current())
					{
						std::lock_guard lock(mutex);
						tick = nullptr;
					}
					std::this_thread::sleep_for(2ms);
				}
			});
		}

		~FakeEngine()
		{
			stop = true;
			frames.join();
		}

		std::vector<Pose> Poses()
		{
			std::lock_guard lock(mutex);
			return poses;
		}

		dvb::tools::recording::PoseDriverBackend backend;
		std::atomic<bool>                        subscribed = false;

	private:
		std::mutex            mutex;
		std::function<bool()> tick;
		std::vector<Pose>     poses;
		std::atomic<bool>     stop = false;
		std::thread           frames;
	};

	json PoseStep(double a_x, int a_wait)
	{
		return json{ { "pose", json::array({ a_x, 0, 0, 0, 0 }) }, { "wait", a_wait } };
	}

	dvb::ToolResult Scenario(ToolRegistry& a_registry, json a_args)
	{
		return a_registry.Invoke("scenario", std::move(a_args), ToolContext{});
	}
}

TEST_CASE("a driven replay visits interpolated poses in order and ends on the last one")
{
	FakeEngine   engine;
	ToolRegistry registry;
	EventBus     events;
	ScenarioService service(
		registry, events,
		ScenarioConfig{ .poseDriver = engine.backend, .poseDriverAllowed = true });
	service.Register();

	const auto result = Scenario(
		registry,
		json{ { "steps", json::array({ PoseStep(0, 150), PoseStep(30, 0) }) } });
	CHECK(result.ok);
	CHECK(result.value.value("status", "") == "completed");
	CHECK(!engine.subscribed);

	const auto poses = engine.Poses();
	CHECK(poses.size() > 3);
	if (poses.size() < 4)
		return;
	CHECK(poses.front().x == 0.0);
	CHECK(poses.back().x == 30.0);
	bool sawBetween = false;
	for (std::size_t i = 1; i < poses.size(); ++i)
	{
		CHECK(poses[i].x >= poses[i - 1].x);
		sawBetween = sawBetween || (poses[i].x > 0.0 && poses[i].x < 30.0);
	}
	CHECK(sawBetween);
}

TEST_CASE("cancelling a driven replay stops the frame hook and further poses")
{
	FakeEngine   engine;
	ToolRegistry registry;
	EventBus     events;
	ScenarioService service(
		registry, events,
		ScenarioConfig{ .poseDriver = engine.backend, .poseDriverAllowed = true });
	service.Register();

	const auto started = Scenario(
		registry,
		json{ { "async", true },
			{ "steps", json::array({ PoseStep(0, 20000), PoseStep(100, 0) }) } });
	CHECK(started.ok);
	if (!started.ok)
		return;
	const auto runId = started.value.at("runId");
	while (engine.Poses().empty())
		std::this_thread::sleep_for(2ms);

	const auto cancel = Scenario(registry, json{ { "action", "cancel" }, { "runId", runId } });
	CHECK(cancel.ok);
	for (int i = 0; i < 1000 && engine.subscribed; ++i)
		std::this_thread::sleep_for(2ms);
	CHECK(!engine.subscribed);

	const auto before = engine.Poses().size();
	std::this_thread::sleep_for(30ms);
	CHECK(engine.Poses().size() == before);
}

TEST_CASE("pose steps need the control permission once a driver is present")
{
	FakeEngine   engine;
	ToolRegistry registry;
	EventBus     events;
	ScenarioService service(
		registry, events, ScenarioConfig{ .poseDriver = engine.backend });
	service.Register();

	const auto result = Scenario(registry, json{ { "steps", json::array({ PoseStep(0, 0) }) } });
	CHECK(!result.ok);
	CHECK(result.errorCode == 403);
	CHECK(engine.Poses().empty());
}
