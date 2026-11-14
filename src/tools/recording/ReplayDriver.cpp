#include "tools/recording/ReplayDriver.h"

#include "GameState.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>

namespace dvb::tools::recording
{
	namespace
	{
		// A larger wall gap is a hitch or loading screen, not play.
		constexpr double kMaxFrameDeltaMs = 250.0;

		double WallNowMs()
		{
			return std::chrono::duration<double, std::milli>(
					   std::chrono::steady_clock::now().time_since_epoch())
			    .count();
		}
	}

	struct ReplaySession::State
	{
		PoseDriverBackend backend;
		Trajectory        trajectory;

		// Held across applyPose so Stop() waits out a frame already in flight.
		mutable std::mutex    mutex;
		std::shared_ptr<void> subscription;
		ReplayStatus          status = ReplayStatus::kRunning;
		std::optional<double> lastWallMs;
		double                clockMs;
		double                holdMs;
		// The pose at the hold time was written; the player is still there.
		bool                  holdApplied = false;
		// The world dropped while held; stay silent until the next HoldUntil.
		bool                  suspended = false;
		// Resumed after a suspension; no pose is written into the new world yet.
		bool                  resuming = false;
		std::optional<Pose>   lastPose;
		int                   lastFrame = -1;
		int                   lastAppliedFrame = -1;
		std::uint64_t         applied = 0;
		std::uint64_t         skippedNotReady = 0;
		int                   maxFrameGap = 0;

		State(PoseDriverBackend a_backend, Trajectory a_trajectory) :
			backend(std::move(a_backend)),
			trajectory(std::move(a_trajectory)),
			clockMs(static_cast<double>(trajectory.StartMs())),
			holdMs(clockMs)
		{}

		bool Live() const
		{
			return status == ReplayStatus::kRunning || status == ReplayStatus::kFinished;
		}

		// Standing at the hold pose, or the world is gone and nothing moves on.
		bool Held() const
		{
			return Live() && (suspended || (clockMs >= holdMs && holdApplied));
		}

		// Like the start of a run: loading is waited out with the clock frozen.
		bool AwaitingPose() const
		{
			return applied == 0 || resuming;
		}

		double Delta(double a_wallMs)
		{
			double delta = lastWallMs ? a_wallMs - *lastWallMs : 0.0;
			lastWallMs = a_wallMs;
			if (!(delta > 0.0))
				return 0.0;
			delta = std::min(delta, kMaxFrameDeltaMs);
			double multiplier = backend.timeScale ? static_cast<double>(backend.timeScale()) : 1.0;
			// A broken multiplier freezes the clock rather than corrupting it.
			if (!std::isfinite(multiplier) || multiplier < 0.0)
				multiplier = 0.0;
			return delta * multiplier;
		}

		bool Advance(double a_wallMs, int a_frame)
		{
			std::lock_guard lock(mutex);
			if (!Live())
				return false;
			// The task queue can run twice in one frame; pose once per frame.
			if (a_frame >= 0 && a_frame == lastFrame)
				return true;
			lastFrame = a_frame;

			const double delta = Delta(a_wallMs);
			if (suspended)
				return true;

			const bool moving = clockMs < holdMs;
			const bool awaitingPose = AwaitingPose();
			// The first pose after a start or a resume must land before the clock moves.
			if (!awaitingPose)
				clockMs = std::min(clockMs + delta, holdMs);

			const auto result = backend.applyPose(trajectory.Sample(clockMs));
			if (result == PoseApply::kApplied)
			{
				++applied;
				resuming = false;
				if (lastAppliedFrame >= 0 && a_frame >= 0)
					maxFrameGap = std::max(maxFrameGap, a_frame - lastAppliedFrame);
				lastAppliedFrame = a_frame;
				lastPose = trajectory.Sample(clockMs);
				holdApplied = clockMs >= holdMs;
				if (clockMs >= static_cast<double>(trajectory.EndMs()))
					status = ReplayStatus::kFinished;
				return true;
			}

			++skippedNotReady;
			// Loading before a pose lands is waited out; only a menu ends it.
			if (awaitingPose)
			{
				if (result != PoseApply::kWorldLeft)
					return true;
			}
			else if (!moving)
			{
				suspended = true;
				holdApplied = false;
				return true;
			}
			status = ReplayStatus::kInterrupted;
			return false;
		}

		void HoldUntil(double a_clockMs)
		{
			std::lock_guard lock(mutex);
			if (a_clockMs > holdMs)
			{
				holdMs = a_clockMs;
				holdApplied = false;
			}
			resuming = resuming || suspended;
			suspended = false;
		}
	};

	ReplaySession::ReplaySession(std::shared_ptr<State> a_state) :
		state_(std::move(a_state))
	{}

	ReplaySession::~ReplaySession()
	{
		Stop();
	}

	std::unique_ptr<ReplaySession> ReplaySession::Start(
		const PoseDriverBackend& a_backend, Trajectory a_trajectory)
	{
		if (!a_backend || a_trajectory.Empty())
			return nullptr;
		auto state = std::make_shared<State>(a_backend, std::move(a_trajectory));
		// Weak: the hook must not keep a dropped session alive.
		auto subscription = a_backend.onFrame([weak = std::weak_ptr(state)] {
			const auto live = weak.lock();
			return live && live->Advance(WallNowMs(), game::CurrentFrame());
		});
		if (!subscription)
			return nullptr;
		{
			std::lock_guard lock(state->mutex);
			state->subscription = std::move(subscription);
		}
		return std::unique_ptr<ReplaySession>(new ReplaySession(std::move(state)));
	}

	bool ReplaySession::Advance(double a_wallMs, int a_frame)
	{
		return state_->Advance(a_wallMs, a_frame);
	}

	void ReplaySession::HoldUntil(double a_clockMs)
	{
		state_->HoldUntil(a_clockMs);
	}

	bool ReplaySession::Held() const
	{
		std::lock_guard lock(state_->mutex);
		return state_->Held();
	}

	void ReplaySession::Stop()
	{
		std::shared_ptr<void> subscription;
		{
			std::lock_guard lock(state_->mutex);
			if (state_->Live())
				state_->status = ReplayStatus::kStopped;
			subscription = std::move(state_->subscription);
		}
	}

	ReplayStatus ReplaySession::Status() const
	{
		std::lock_guard lock(state_->mutex);
		return state_->status;
	}

	json ReplaySession::Snapshot() const
	{
		std::lock_guard lock(state_->mutex);
		json snapshot{
			{ "clockMs", state_->clockMs },
			{ "holdMs", state_->holdMs },
			{ "held", state_->Held() },
			{ "suspended", state_->suspended },
			{ "interrupted", state_->status == ReplayStatus::kInterrupted },
			{ "applied", state_->applied },
			{ "skippedNotReady", state_->skippedNotReady },
			{ "maxFrameGap", state_->maxFrameGap },
		};
		if (const auto& pose = state_->lastPose)
			snapshot["pose"] = json::array(
				{ pose->x, pose->y, pose->z, pose->yawDeg, pose->pitchDeg });
		return snapshot;
	}
}
