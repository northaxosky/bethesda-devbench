#include "test_framework.h"

#include "tools/recording/ReplayTrajectory.h"

#include <algorithm>
#include <cmath>

using dvb::json;
using dvb::tools::recording::ExtractPoseCues;
using dvb::tools::recording::Interpolation;
using dvb::tools::recording::InterpolationFor;
using dvb::tools::recording::Pose;
using dvb::tools::recording::PoseKeyframe;
using dvb::tools::recording::ShortestArcDeltaDeg;
using dvb::tools::recording::Trajectory;

namespace
{
	bool Near(double a_a, double a_b, double a_eps = 1e-6)
	{
		return std::fabs(a_a - a_b) <= a_eps;
	}

	PoseKeyframe Key(std::int64_t a_ms, double a_x, double a_yaw = 0.0, double a_pitch = 0.0)
	{
		return { a_ms, Pose{ a_x, 0.0, 0.0, a_yaw, a_pitch } };
	}
}

TEST_CASE("sampling hits keyframes and clamps outside the clock")
{
	const Trajectory t({ Key(100, 1.0, 0.0, 0.0), Key(200, 11.0, 90.0, 20.0) });
	CHECK(Near(t.Sample(100).x, 1.0));
	CHECK(Near(t.Sample(200).x, 11.0));
	CHECK(Near(t.Sample(-50).x, 1.0));
	CHECK(Near(t.Sample(1000).x, 11.0));
	CHECK(t.StartMs() == 100);
	CHECK(t.EndMs() == 200);
	const Pose mid = t.Sample(150);
	CHECK(Near(mid.yawDeg, 45.0));
	CHECK(Near(mid.pitchDeg, 10.0));
}

TEST_CASE("yaw takes the shortest arc across the 0/360 seam")
{
	CHECK(Near(ShortestArcDeltaDeg(359.0, 1.0), 2.0));
	CHECK(Near(ShortestArcDeltaDeg(1.0, 359.0), -2.0));

	const Trajectory t({ Key(0, 0.0, 359.0), Key(100, 0.0, 1.0) });
	CHECK(Near(t.Sample(25).yawDeg, 359.5));
	const double late = t.Sample(75).yawDeg;
	CHECK(late >= 0.0 && late < 360.0);
}

TEST_CASE("a teleport gap holds then snaps instead of sliding across the map")
{
	const Trajectory t({ Key(0, 0.0), Key(100, 50000.0), Key(200, 50010.0) });
	CHECK(Near(t.Sample(60).x, 0.0));
	CHECK(Near(t.Sample(99.9).x, 0.0));
	CHECK(Near(t.Sample(100).x, 50000.0));
	CHECK(Near(t.Sample(150).x, 50005.0));
}

TEST_CASE("catmull-rom passes through keyframes and stays monotone on a monotone path")
{
	std::vector<PoseKeyframe> keys;
	for (int i = 0; i < 6; ++i)
		keys.push_back(Key(i * 50, i * i * 4.0));
	const Trajectory spline(keys, Interpolation::kCatmullRom);
	for (const auto& key : keys)
		CHECK(Near(spline.Sample(static_cast<double>(key.tMs)).x, key.pose.x, 1e-9));

	double previous = -1e9;
	for (double ms = 0; ms <= 250; ms += 5.0)
	{
		const double x = spline.Sample(ms).x;
		CHECK(x >= previous - 1e-9);
		previous = x;
	}
}

TEST_CASE("catmull-rom does not overshoot into a teleport")
{
	const Trajectory t(
		{ Key(0, 0.0), Key(50, 10.0), Key(100, 90000.0), Key(150, 90010.0) },
		Interpolation::kCatmullRom);
	for (double ms = 50; ms < 100; ms += 1.0)
		CHECK(Near(t.Sample(ms).x, 10.0, 1e-9));
}

TEST_CASE("unsorted keyframes are ordered and a repeated time keeps the later pose")
{
	const Trajectory t({ Key(100, 10.0), Key(0, 0.0), Key(100, 20.0) });
	CHECK(t.StartMs() == 0);
	CHECK(t.EndMs() == 100);
	CHECK(Near(t.Sample(100).x, 20.0));
}

TEST_CASE("linear is the default and never leaves the segment on sparse keyframes")
{
	const std::vector<PoseKeyframe> keys{ Key(0, 0.0), Key(1000, 100.0), Key(2000, 100.0), Key(3000, 0.0) };
	const Trajectory                linear(keys);
	for (double ms = 0; ms <= 3000; ms += 10.0)
	{
		const double x = linear.Sample(ms).x;
		CHECK(x >= -1e-9 && x <= 100.0 + 1e-9);
	}

	double peak = 0.0;
	const Trajectory spline(keys, Interpolation::kCatmullRom);
	for (double ms = 0; ms <= 3000; ms += 10.0)
		peak = std::max(peak, spline.Sample(ms).x);
	CHECK(peak > 100.0);
}

TEST_CASE("only recorder-dense keyframes select the spline")
{
	std::vector<PoseKeyframe> dense;
	for (int i = 0; i < 20; ++i)
		dense.push_back(Key(i * 10, i * 1.0));
	CHECK(InterpolationFor(dense) == Interpolation::kCatmullRom);

	auto sparse = dense;
	sparse.push_back(Key(190 + 500, 100.0));
	CHECK(InterpolationFor(sparse) == Interpolation::kLinear);
}

TEST_CASE("pose cues follow atMs and ignore settle waits and other steps")
{
	const json steps = json::array({
		json{ { "pose", json::array({ 1, 0, 0, 0, 0 }) }, { "atMs", 100 }, { "wait", 50 } },
		json{ { "waitUntil", "noBlockingMenu" } },
		json{ { "wait", 500 } },
		json{ { "tool", "capture" } },
		json{ { "wait", 50 } },
		json{ { "pose", json::array({ 2, 0, 0, 0, 0 }) }, { "atMs", 200 }, { "wait", 25 } },
		json{ { "pose", json::array({ 3, 0, 0, 0, 0 }) } },
	});
	const auto cues = ExtractPoseCues(steps);
	CHECK(cues.size() == 3);
	if (cues.size() != 3)
		return;
	CHECK(cues[0].stepIndex == 0);
	CHECK(cues[0].key.tMs == 100);
	CHECK(cues[0].holdUntilMs == 150);
	CHECK(cues[1].stepIndex == 5);
	CHECK(cues[1].key.tMs == 200);
	CHECK(cues[1].holdUntilMs == 225);
	// No atMs: the pose follows the previous pose's wait only.
	CHECK(cues[2].key.tMs == 225);
}