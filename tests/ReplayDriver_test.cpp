#include "test_framework.h"

#include "tools/scenario/ScenarioTool.h"

using dvb::EventBus;
using dvb::json;
using dvb::ToolContext;
using dvb::ToolDescriptor;
using dvb::ToolRegistry;
using dvb::tools::recording::Pose;
using dvb::tools::recording::PoseApply;
using dvb::tools::recording::PoseDriverBackend;
using dvb::tools::recording::PoseKeyframe;
using dvb::tools::recording::ReplaySession;
using dvb::tools::recording::ReplayStatus;
using dvb::tools::recording::Trajectory;
using dvb::tools::scenario::ScenarioConfig;
using dvb::tools::scenario::ScenarioService;

namespace
{
	// An engine whose frame hook the test pulls by hand.
	struct FakeEngine
	{
		PoseDriverBackend backend;
		PoseApply         next = PoseApply::kApplied;
		std::vector<Pose> poses;
		int               subscriptions = 0;
		int               released = 0;
		// Runs the hook once when it is subscribed, like a first frame.
		bool              tickOnSubscribe = false;

		FakeEngine()
		{
			backend.onFrame = [this](std::function<bool()> a_tick) {
				++subscriptions;
				if (tickOnSubscribe)
					a_tick();
				return std::shared_ptr<void>(new int(0), [this](void* a_p) {
					++released;
					delete static_cast<int*>(a_p);
				});
			};
			backend.applyPose = [this](const Pose& a_pose) {
				if (next == PoseApply::kApplied)
					poses.push_back(a_pose);
				return next;
			};
		}
	};

	Trajectory Line()
	{
		return Trajectory({
			PoseKeyframe{ 100, Pose{ 0.0, 0.0, 0.0, 0.0, 0.0 } },
			PoseKeyframe{ 200, Pose{ 100.0, 0.0, 0.0, 0.0, 0.0 } },
		});
	}

	// One 16 ms frame per call.
	struct Frames
	{
		ReplaySession& session;
		double         wallMs = 0.0;
		int            frame = 0;

		bool Tick(double a_deltaMs = 16.0)
		{
			wallMs += a_deltaMs;
			return session.Advance(wallMs, ++frame);
		}

		void RunUntilHeld()
		{
			for (int guard = 0; guard < 1000 && !session.Held(); ++guard)
				Tick();
		}
	};

	json PoseStep(double a_x, int a_wait = 0)
	{
		return json{ { "pose", json::array({ a_x, 0, 0, 0, 0 }) }, { "wait", a_wait } };
	}
}

TEST_CASE("a step between two poses sees the clock frozen at the hold time")
{
	FakeEngine engine;
	auto       session = ReplaySession::Start(engine.backend, Line());
	CHECK(session != nullptr);
	if (!session)
		return;
	Frames frames{ *session };

	// A checkpoint at 150 ms between keyframes at 100 and 200.
	session->HoldUntil(150.0);
	frames.RunUntilHeld();
	CHECK(session->Held());
	const auto held = session->Snapshot();
	CHECK(held.at("clockMs") == 150.0);
	CHECK(held.at("pose").at(0) == 50.0);

	// Settle waits, assertions and the capture run while frames keep coming.
	const auto appliedAtHold = engine.poses.size();
	for (int i = 0; i < 200; ++i)
		frames.Tick(i % 2 ? 250.0 : 3.0);
	const auto later = session->Snapshot();
	CHECK(later.at("clockMs") == 150.0);
	CHECK(later.at("pose") == held.at("pose"));
	CHECK(session->Held());
	CHECK(engine.poses.size() > appliedAtHold);
	for (std::size_t i = appliedAtHold; i < engine.poses.size(); ++i)
		CHECK(engine.poses[i].x == 50.0);

	// Only the next pose step lets the clock move on.
	session->HoldUntil(200.0);
	frames.RunUntilHeld();
	CHECK(session->Snapshot().at("clockMs") == 200.0);
	CHECK(session->Status() == ReplayStatus::kFinished);
	CHECK(engine.poses.back().x == 100.0);
}

TEST_CASE("the first pose lands before the clock starts, loading included")
{
	FakeEngine engine;
	auto       session = ReplaySession::Start(engine.backend, Line());
	if (!session)
		return;
	Frames frames{ *session };
	session->HoldUntil(200.0);

	engine.next = PoseApply::kNotReady;
	for (int i = 0; i < 40; ++i)
		CHECK(frames.Tick(100.0));
	CHECK(session->Snapshot().at("clockMs") == 100.0);

	engine.next = PoseApply::kApplied;
	frames.Tick();
	CHECK(engine.poses.front().x == 0.0);
}

TEST_CASE("losing the world while the clock moves ends the session")
{
	for (const auto lost : { PoseApply::kNotReady, PoseApply::kWorldLeft })
	{
		FakeEngine engine;
		auto       session = ReplaySession::Start(engine.backend, Line());
		if (!session)
			return;
		Frames frames{ *session };
		session->HoldUntil(200.0);
		frames.Tick();
		frames.Tick();

		engine.next = lost;
		CHECK(!frames.Tick());
		CHECK(session->Status() == ReplayStatus::kInterrupted);
		CHECK(!session->Held());
		const auto written = engine.poses.size();

		// Back in a world, nothing writes the old coordinates into it.
		engine.next = PoseApply::kApplied;
		CHECK(!frames.Tick());
		CHECK(engine.poses.size() == written);
	}
}

TEST_CASE("losing the world while held waits for the next pose step")
{
	FakeEngine engine;
	auto       session = ReplaySession::Start(engine.backend, Line());
	if (!session)
		return;
	Frames frames{ *session };
	session->HoldUntil(150.0);
	frames.RunUntilHeld();

	// A planned load: the old pose must not follow into the new world.
	engine.next = PoseApply::kNotReady;
	CHECK(frames.Tick());
	CHECK(session->Status() == ReplayStatus::kRunning);
	engine.next = PoseApply::kApplied;
	const auto written = engine.poses.size();
	for (int i = 0; i < 10; ++i)
		CHECK(frames.Tick());
	CHECK(engine.poses.size() == written);

	session->HoldUntil(200.0);
	frames.RunUntilHeld();
	CHECK(session->Snapshot().at("clockMs") == 200.0);
	CHECK(engine.poses.size() > written);
}

TEST_CASE("a planned load between poses is waited out, not an interruption")
{
	FakeEngine engine;
	auto       session = ReplaySession::Start(engine.backend, Line());
	if (!session)
		return;
	Frames frames{ *session };
	session->HoldUntil(150.0);
	frames.RunUntilHeld();

	// The load drops the world; the next pose step arrives while it is still gone.
	engine.next = PoseApply::kNotReady;
	CHECK(frames.Tick());
	session->HoldUntil(200.0);
	for (int i = 0; i < 40; ++i)
		CHECK(frames.Tick(100.0));
	CHECK(session->Status() == ReplayStatus::kRunning);
	CHECK(session->Snapshot().at("clockMs") == 150.0);

	// The old pose lands first in the new world, then the clock moves on.
	engine.next = PoseApply::kApplied;
	CHECK(frames.Tick());
	CHECK(engine.poses.back().x == 50.0);
	CHECK(session->Snapshot().at("clockMs") == 150.0);
	frames.RunUntilHeld();
	CHECK(session->Snapshot().at("clockMs") == 200.0);
	CHECK(session->Status() == ReplayStatus::kFinished);
}

TEST_CASE("hand-written pose steps teleport one by one unless smoothing is requested")
{
	FakeEngine engine;
	engine.tickOnSubscribe = true;
	ToolRegistry registry;
	EventBus     events;
	std::vector<std::size_t> appliedAtProbe;
	ToolDescriptor           probe;
	probe.name = "probe";
	probe.description = "records how many poses were applied so far";
	registry.Register(probe, [&](const json&, const ToolContext&) {
		appliedAtProbe.push_back(engine.poses.size());
		return json::object();
	});
	ScenarioService service(
		registry, events,
		ScenarioConfig{ .poseDriver = engine.backend, .poseDriverAllowed = true });
	service.Register();

	// [pose A, wait] [probe] [pose B]: the player stays at A until B.
	const auto result = registry.Invoke(
		"scenario",
		json{ { "steps", json::array({ PoseStep(10, 0), json{ { "tool", "probe" } },
									   PoseStep(20, 0), json{ { "tool", "probe" } } }) } },
		ToolContext{});
	CHECK(result.ok);
	CHECK(result.value.value("status", "") == "completed");
	CHECK(engine.poses.size() == 2);
	CHECK((appliedAtProbe == std::vector<std::size_t>{ 1, 2 }));
	if (engine.poses.size() == 2)
	{
		CHECK(engine.poses[0].x == 10.0);
		CHECK(engine.poses[1].x == 20.0);
	}
	CHECK(engine.subscriptions == 2);
	CHECK(engine.released == 2);
	for (const auto& step : result.value.at("results"))
		if (step.at("kind") == "pose")
			CHECK(step.at("driven") == false);
}

TEST_CASE("pose steps need the control permission once a driver is present")
{
	FakeEngine   engine;
	ToolRegistry registry;
	EventBus     events;
	ScenarioService service(
		registry, events, ScenarioConfig{ .poseDriver = engine.backend });
	service.Register();

	const auto result = registry.Invoke(
		"scenario", json{ { "steps", json::array({ PoseStep(0) }) } }, ToolContext{});
	CHECK(!result.ok);
	CHECK(result.errorCode == 403);
	CHECK(engine.poses.empty());
}