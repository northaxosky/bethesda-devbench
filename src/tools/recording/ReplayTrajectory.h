#pragma once

#include <cstdint>
#include <vector>

namespace dvb::tools::recording
{
	// Recorded pose; same units and order as the recording's [x, y, z, yaw, pitch].
	struct Pose
	{
		double x = 0.0;
		double y = 0.0;
		double z = 0.0;
		double yawDeg = 0.0;
		double pitchDeg = 0.0;
	};

	struct PoseKeyframe
	{
		std::int64_t tMs = 0;
		Pose         pose;
	};

	// A gap wider than this is a teleport (cell load, coc), not movement: hold, then snap.
	inline constexpr double kTeleportDistanceUnits = 2000.0;

	double ShortestArcDeltaDeg(double a_fromDeg, double a_toDeg);

	// The pose as a pure function of elapsed time: Catmull-Rom through the keyframes so
	// velocity stays continuous for temporal effects; outside the clock it clamps to the ends.
	class Trajectory
	{
	public:
		explicit Trajectory(std::vector<PoseKeyframe> a_keyframes);

		[[nodiscard]] bool         Empty() const { return m_keyframes.empty(); }
		[[nodiscard]] std::int64_t StartMs() const { return m_keyframes.empty() ? 0 : m_keyframes.front().tMs; }
		[[nodiscard]] std::int64_t EndMs() const { return m_keyframes.empty() ? 0 : m_keyframes.back().tMs; }

		[[nodiscard]] Pose Sample(double a_tMs) const;

	private:
		[[nodiscard]] bool   IsTeleport(std::size_t a_index) const;
		[[nodiscard]] double Tangent(std::size_t a_index, double Pose::* a_axis) const;

		std::vector<PoseKeyframe> m_keyframes;
	};
}
