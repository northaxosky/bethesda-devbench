#include "tools/recording/ReplayTrajectory.h"

#include <algorithm>
#include <cmath>

namespace dvb::tools::recording
{
	namespace
	{
		constexpr double kFullTurnDeg = 360.0;
		constexpr double kHalfTurnDeg = 180.0;

		double NormalizeDeg(double a_deg)
		{
			const double d = std::fmod(a_deg, kFullTurnDeg);
			return d < 0.0 ? d + kFullTurnDeg : d;
		}

		double Distance(const Pose& a_a, const Pose& a_b)
		{
			return std::sqrt(
				(a_a.x - a_b.x) * (a_a.x - a_b.x) +
				(a_a.y - a_b.y) * (a_a.y - a_b.y) +
				(a_a.z - a_b.z) * (a_a.z - a_b.z));
		}
	}

	double ShortestArcDeltaDeg(double a_fromDeg, double a_toDeg)
	{
		double delta = std::fmod(a_toDeg - a_fromDeg, kFullTurnDeg);
		if (delta > kHalfTurnDeg)
			delta -= kFullTurnDeg;
		else if (delta <= -kHalfTurnDeg)
			delta += kFullTurnDeg;
		return delta;
	}

	Interpolation InterpolationFor(const std::vector<PoseKeyframe>& a_keyframes)
	{
		std::vector<std::int64_t> times;
		times.reserve(a_keyframes.size());
		for (const auto& key : a_keyframes)
			times.push_back(key.tMs);
		std::ranges::sort(times);
		for (std::size_t index = 1; index < times.size(); ++index)
			if (times[index] - times[index - 1] > kDenseKeyframeGapMs)
				return Interpolation::kLinear;
		return Interpolation::kCatmullRom;
	}

	std::vector<PoseCue> ExtractPoseCues(const json& a_steps)
	{
		std::vector<PoseCue> cues;
		if (!a_steps.is_array())
			return cues;
		std::int64_t clockMs = 0;
		for (std::size_t index = 0; index < a_steps.size(); ++index)
		{
			const auto& step = a_steps[index];
			if (!step.is_object())
				continue;
			if (const auto at = step.find("atMs"); at != step.end() && at->is_number())
				clockMs = at->get<std::int64_t>();
			std::int64_t waitMs = 0;
			if (const auto wait = step.find("wait"); wait != step.end() && wait->is_number())
				waitMs = std::max<std::int64_t>(0, wait->get<std::int64_t>());
			if (const auto pose = step.find("pose"); pose != step.end() && pose->is_array() &&
													 pose->size() == 5)
			{
				PoseCue cue;
				cue.stepIndex = index;
				cue.key = { clockMs,
					Pose{ (*pose)[0].get<double>(), (*pose)[1].get<double>(),
						(*pose)[2].get<double>(), (*pose)[3].get<double>(),
						(*pose)[4].get<double>() } };
				cue.holdUntilMs = clockMs + waitMs;
				cues.push_back(cue);
			}
			clockMs += waitMs;
		}
		return cues;
	}

	Trajectory::Trajectory(std::vector<PoseKeyframe> a_keyframes, Interpolation a_mode) :
		m_keyframes(std::move(a_keyframes)), m_mode(a_mode)
	{
		std::ranges::stable_sort(m_keyframes, [](const PoseKeyframe& a, const PoseKeyframe& b) {
			return a.tMs < b.tMs;
		});
		std::vector<PoseKeyframe> unique;
		for (const auto& key : m_keyframes)
		{
			if (!unique.empty() && unique.back().tMs == key.tMs)
				unique.back() = key;
			else
				unique.push_back(key);
		}
		m_keyframes = std::move(unique);
	}

	bool Trajectory::IsTeleport(std::size_t a_index) const
	{
		return Distance(m_keyframes[a_index].pose, m_keyframes[a_index + 1].pose) >
		       kTeleportDistanceUnits;
	}

	// Finite-difference tangent that ignores neighbours across a teleport.
	double Trajectory::Tangent(std::size_t a_index, double Pose::* a_axis) const
	{
		const bool hasPrev = a_index > 0 && !IsTeleport(a_index - 1);
		const bool hasNext = a_index + 1 < m_keyframes.size() && !IsTeleport(a_index);
		const auto value = [&](std::size_t i) { return m_keyframes[i].pose.*a_axis; };
		const auto time = [&](std::size_t i) { return static_cast<double>(m_keyframes[i].tMs); };
		if (hasPrev && hasNext)
			return (value(a_index + 1) - value(a_index - 1)) / (time(a_index + 1) - time(a_index - 1));
		if (hasNext)
			return (value(a_index + 1) - value(a_index)) / (time(a_index + 1) - time(a_index));
		if (hasPrev)
			return (value(a_index) - value(a_index - 1)) / (time(a_index) - time(a_index - 1));
		return 0.0;
	}

	Pose Trajectory::Sample(double a_tMs) const
	{
		if (m_keyframes.empty())
			return {};
		if (a_tMs <= static_cast<double>(m_keyframes.front().tMs))
			return m_keyframes.front().pose;
		if (a_tMs >= static_cast<double>(m_keyframes.back().tMs))
			return m_keyframes.back().pose;

		const auto upper = std::upper_bound(
			m_keyframes.begin(), m_keyframes.end(), a_tMs,
			[](double a_t, const PoseKeyframe& a_key) { return a_t < static_cast<double>(a_key.tMs); });
		const auto  next = static_cast<std::size_t>(upper - m_keyframes.begin());
		const auto  prev = next - 1;
		const Pose& a = m_keyframes[prev].pose;
		const Pose& b = m_keyframes[next].pose;
		if (IsTeleport(prev))
			return a;

		const double t0 = static_cast<double>(m_keyframes[prev].tMs);
		const double dt = static_cast<double>(m_keyframes[next].tMs) - t0;
		const double u = (a_tMs - t0) / dt;

		const auto blend = [&](double Pose::* a_axis) {
			const double p0 = a.*a_axis;
			const double p1 = b.*a_axis;
			if (m_mode == Interpolation::kLinear)
				return p0 + (p1 - p0) * u;
			const double u2 = u * u;
			const double u3 = u2 * u;
			return (2 * u3 - 3 * u2 + 1) * p0 + (u3 - 2 * u2 + u) * dt * Tangent(prev, a_axis) +
			       (-2 * u3 + 3 * u2) * p1 + (u3 - u2) * dt * Tangent(next, a_axis);
		};
		Pose out;
		out.x = blend(&Pose::x);
		out.y = blend(&Pose::y);
		out.z = blend(&Pose::z);
		out.yawDeg = NormalizeDeg(a.yawDeg + ShortestArcDeltaDeg(a.yawDeg, b.yawDeg) * u);
		out.pitchDeg = a.pitchDeg + (b.pitchDeg - a.pitchDeg) * u;
		return out;
	}
}
