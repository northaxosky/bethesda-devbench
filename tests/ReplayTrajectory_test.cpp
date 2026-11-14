#include "test_framework.h"

#include "tools/recording/ReplayTrajectory.h"

#include <cmath>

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
	const Trajectory spline(keys);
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
	const Trajectory t({ Key(0, 0.0), Key(50, 10.0), Key(100, 90000.0), Key(150, 90010.0) });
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
