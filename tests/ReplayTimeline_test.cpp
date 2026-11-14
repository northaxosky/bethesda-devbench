#include "test_framework.h"

#include "tools/recording/ReplayTimeline.h"

using dvb::json;
using dvb::tools::recording::IsExteriorGridMove;
using dvb::tools::recording::ReadSceneRef;
using dvb::tools::recording::ReplayTimeline;

namespace
{
	json Plan(const ReplayTimeline& a_timeline, bool a_interpolate)
	{
		auto copy = a_timeline;
		json steps = json::array();
		copy.AppendTo(steps, a_interpolate);
		return steps;
	}

	json Pose(double a_x)
	{
		return json{ { "pose", json::array({ a_x, 0, 0, 0, 0 }) }, { "atMs", 0 } };
	}

	json Scene(bool a_interior, int a_worldspace, double a_x = 0.0)
	{
		return json{ { "interior", a_interior }, { "worldspaceFormID", a_worldspace },
			{ "anchor", json{ { "x", a_x }, { "y", 0.0 } } } };
	}

	std::vector<std::string> Kinds(const json& a_steps)
	{
		std::vector<std::string> kinds;
		for (const auto& step : a_steps)
			if (step.contains("pose"))
				kinds.push_back("pose");
			else if (step.contains("waitFor"))
				kinds.push_back("waitFor");
			else if (step.contains("waitUntil"))
				kinds.push_back("waitUntil");
			else if (step.contains("wait"))
				kinds.push_back("wait");
			else
				kinds.push_back(step.value("tool", std::string("?")) + ":" +
								step.at("args").value("action", std::string{}));
		return kinds;
	}
}

TEST_CASE("a recorded load waits for the loading screen and the player")
{
	ReplayTimeline timeline;
	timeline.Add(100, Pose(1));
	timeline.AddGameAction(100, "load", "Slot");
	timeline.Add(300, Pose(2));
	timeline.AddGameAction(400, "save", "Slot");

	const auto kinds = Kinds(Plan(timeline, true));
	const std::vector<std::string> expected{
		"wait", "pose", "game:load", "waitFor", "waitUntil", "pose", "game:save",
	};
	CHECK(kinds == expected);
}

TEST_CASE("a transition sorts ahead of a pose at the same time")
{
	ReplayTimeline timeline;
	timeline.Add(100, Pose(1));
	timeline.AddCellTransition(100, json{ { "interior", true } });

	const auto kinds = Kinds(Plan(timeline, true));
	const std::vector<std::string> expected{
		"wait", "record:transition", "waitFor", "waitUntil", "pose",
	};
	CHECK(kinds == expected);
}

TEST_CASE("exterior cell borders are not transitions but interiors and worldspaces are")
{
	const auto exterior = *ReadSceneRef(Scene(false, 60));
	CHECK(IsExteriorGridMove(exterior, *ReadSceneRef(Scene(false, 60))));
	CHECK(!IsExteriorGridMove(exterior, *ReadSceneRef(Scene(false, 61))));
	CHECK(!IsExteriorGridMove(exterior, *ReadSceneRef(Scene(true, 60))));
	CHECK(!IsExteriorGridMove(*ReadSceneRef(Scene(true, 60)), exterior));
}

TEST_CASE("a far move inside one worldspace is fast travel and keeps its transition")
{
	const auto from = *ReadSceneRef(Scene(false, 60));
	CHECK(IsExteriorGridMove(from, *ReadSceneRef(Scene(false, 60, 4096))));
	CHECK(!IsExteriorGridMove(from, *ReadSceneRef(Scene(false, 60, 40000))));
	CHECK(!IsExteriorGridMove(from, *ReadSceneRef(json{ { "interior", false }, { "worldspaceFormID", 60 } })));
}

TEST_CASE("smooth replay spends the gap after a non-pose item on the pose clock")
{
	ReplayTimeline timeline;
	timeline.Add(100, json{ { "tool", "capture" }, { "args", json{ { "action", "x" } } } });
	timeline.Add(300, Pose(2));

	const std::vector<std::string> smooth{ "wait", "capture:x", "pose" };
	CHECK(Kinds(Plan(timeline, true)) == smooth);
	const std::vector<std::string> teleport{ "wait", "capture:x", "wait", "pose" };
	CHECK(Kinds(Plan(timeline, false)) == teleport);
}
