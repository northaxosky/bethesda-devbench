#pragma once

#include "Json.h"

#include <cstdint>
#include <vector>

namespace dvb::tools::recording
{
	// Same units and order as a recording's [x, y, z, yaw, pitch].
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

	enum class Interpolation
	{
		kLinear,
		kCatmullRom,
	};

	// A wider gap is a teleport, not movement: hold, then snap.
	inline constexpr double kTeleportDistanceUnits = 2000.0;

	// Splines overshoot sparse keys into walls; only dense ones use one.
	inline constexpr std::int64_t kDenseKeyframeGapMs = 100;

	double ShortestArcDeltaDeg(double a_fromDeg, double a_toDeg);

	// Catmull-Rom only when every gap is dense; otherwise linear.
	Interpolation InterpolationFor(const std::vector<PoseKeyframe>& a_keyframes);

	// A pose step's keyframe and the clock time it holds until (next item).
	struct PoseCue
	{
		std::size_t  stepIndex = 0;
		PoseKeyframe key;
		std::int64_t holdUntilMs = 0;
	};

	// Poses sit at their atMs, else at the sum of preceding waits.
	std::vector<PoseCue> ExtractPoseCues(const json& a_steps);

	// The pose as a pure function of time; clamps outside the keyframes.
	class Trajectory
	{
	public:
		explicit Trajectory(
			std::vector<PoseKeyframe> a_keyframes,
			Interpolation             a_mode = Interpolation::kLinear);

		[[nodiscard]] bool         Empty() const { return m_keyframes.empty(); }
		[[nodiscard]] std::int64_t StartMs() const { return m_keyframes.empty() ? 0 : m_keyframes.front().tMs; }
		[[nodiscard]] std::int64_t EndMs() const { return m_keyframes.empty() ? 0 : m_keyframes.back().tMs; }

		[[nodiscard]] Pose Sample(double a_tMs) const;

	private:
		[[nodiscard]] bool   IsTeleport(std::size_t a_index) const;
		[[nodiscard]] double Tangent(std::size_t a_index, double Pose::* a_axis) const;

		std::vector<PoseKeyframe> m_keyframes;
		Interpolation             m_mode;
	};
}
