#pragma once

#include "Json.h"
#include "tools/recording/ReplayTrajectory.h"

#include <functional>
#include <memory>
#include <optional>

namespace dvb::tools::recording
{
	enum class PoseApply
	{
		kApplied,
		kNotReady,  // no live player yet (loading)
		kWorldLeft,  // main menu
	};

	// Per-frame pose seam; both callbacks run on the game's main thread.
	struct PoseDriverBackend
	{
		// Calls a_tick every frame until it returns false or the handle drops.
		std::function<std::shared_ptr<void>(std::function<bool()>)> onFrame;

		// Applies a whole pose in one step. Must not retain engine objects.
		std::function<PoseApply(const Pose&)> applyPose;

		// Engine global time multiplier; empty means 1.
		std::function<float()> timeScale;

		[[nodiscard]] explicit operator bool() const { return onFrame && applyPose; }
	};

	enum class ReplayStatus
	{
		kRunning,
		kFinished,  // final pose reached; still holding it
		kInterrupted,  // the world was lost while the clock was moving
		kStopped,
	};

	// The clock runs on game time but never passes the hold time.
	class ReplaySession
	{
	public:
		// Null when the backend lacks a frame hook or pose writer.
		static std::unique_ptr<ReplaySession> Start(
			const PoseDriverBackend& a_backend, Trajectory a_trajectory);
		~ReplaySession();

		ReplaySession(const ReplaySession&) = delete;
		ReplaySession& operator=(const ReplaySession&) = delete;

		// One frame at wall time a_wallMs; false once the hook is not needed.
		bool Advance(double a_wallMs, int a_frame);

		// Runs the clock to a_clockMs; after a load it restarts at a_atMs.
		void HoldUntil(double a_clockMs, std::optional<double> a_atMs = std::nullopt);

		// True once the clock sits at the hold time with that pose written.
		[[nodiscard]] bool         Held() const;
		[[nodiscard]] ReplayStatus Status() const;

		// Clock, hold time, last applied pose, and frame counters.
		[[nodiscard]] json Snapshot() const;

		// Idempotent; once it returns no further pose is applied.
		void Stop();

		struct State;

	private:
		explicit ReplaySession(std::shared_ptr<State> a_state);

		std::shared_ptr<State> state_;
	};
}
