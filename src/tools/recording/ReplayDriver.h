#pragma once

#include "Json.h"
#include "tools/recording/ReplayTrajectory.h"

#include <functional>
#include <memory>

namespace dvb::tools::recording
{
	enum class PoseApply
	{
		kApplied,
		kNotReady,  // no live player yet (loading); try again next frame
		kWorldLeft,  // the session ended (main menu); the replay must stop
	};

	// Per-frame pose replay seam. Both callbacks run on the game's main thread.
	struct PoseDriverBackend
	{
		// Calls a_tick once per engine frame until it returns false or the handle drops.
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
		kFinished,  // final pose applied
		kWorldLeft,
		kStopped,
	};

	// Drives the player along a trajectory, one pose per engine frame, on game time: wall
	// delta per frame (hitches clamped) times the engine time multiplier. Dropping it stops it.
	class ReplaySession
	{
	public:
		// Null when the backend lacks a frame hook or pose writer.
		static std::unique_ptr<ReplaySession> Start(const PoseDriverBackend& a_backend, Trajectory a_trajectory);
		~ReplaySession();

		ReplaySession(const ReplaySession&) = delete;
		ReplaySession& operator=(const ReplaySession&) = delete;

		// One engine frame at a_wallMs; a_frame < 0 when the frame counter is unreadable.
		// Returns false once the frame hook is no longer needed.
		bool Advance(double a_wallMs, int a_frame);

		// Idempotent; once it returns no further pose is applied.
		void Stop();

		// Game ms since Start. Keeps running after the final pose until Stop.
		[[nodiscard]] double       ElapsedMs() const;
		[[nodiscard]] ReplayStatus Status() const;
		[[nodiscard]] json         Stats() const;

		struct State;

	private:
		explicit ReplaySession(std::shared_ptr<State> a_state);

		std::shared_ptr<State> state_;
	};
}
