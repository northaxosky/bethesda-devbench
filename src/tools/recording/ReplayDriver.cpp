#include "tools/recording/ReplayDriver.h"

#include "GameState.h"

#include <algorithm>
#include <atomic>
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
		mutable std::mutex     mutex;
		std::shared_ptr<void>  subscription;
		ReplayStatus           status = ReplayStatus::kRunning;
		std::optional<double>  lastWallMs;
		double                 elapsedMs = 0.0;
		bool                   finished = false;
		int                    lastFrame = -1;
		int                    lastAppliedFrame = -1;
		std::uint64_t          applied = 0;
		std::uint64_t          skippedNotReady = 0;
		int                    maxFrameGap = 0;
		std::atomic<double>    elapsedPublished{ 0.0 };
		std::atomic<ReplayStatus> statusPublished{ ReplayStatus::kRunning };

		State(PoseDriverBackend a_backend, Trajectory a_trajectory) :
			backend(std::move(a_backend)), trajectory(std::move(a_trajectory))
		{}

		void SetStatus(ReplayStatus a_status)
		{
			status = a_status;
			statusPublished.store(a_status, std::memory_order_relaxed);
		}

		bool Advance(double a_wallMs, int a_frame)
		{
			std::lock_guard lock(mutex);
			if (status == ReplayStatus::kStopped || status == ReplayStatus::kWorldLeft)
				return false;
			// The task queue can run twice in one frame; pose once per frame.
			if (a_frame >= 0 && a_frame == lastFrame)
				return true;
			lastFrame = a_frame;

			double delta = lastWallMs ? a_wallMs - *lastWallMs : 0.0;
			lastWallMs = a_wallMs;
			if (!(delta > 0.0))
				delta = 0.0;
			delta = std::min(delta, kMaxFrameDeltaMs);
			double multiplier = backend.timeScale ? static_cast<double>(backend.timeScale()) : 1.0;
			// A broken multiplier freezes the clock rather than corrupting it.
			if (!std::isfinite(multiplier) || multiplier < 0.0)
				multiplier = 0.0;
			const double elapsed = elapsedMs + delta * multiplier;
			elapsedMs = elapsed;
			elapsedPublished.store(elapsed, std::memory_order_relaxed);

			if (finished)
				return true;

			const double t = static_cast<double>(trajectory.StartMs()) + elapsed;
			switch (backend.applyPose(trajectory.Sample(t)))
			{
				case PoseApply::kApplied:
					++applied;
					if (lastAppliedFrame >= 0 && a_frame >= 0)
						maxFrameGap = std::max(maxFrameGap, a_frame - lastAppliedFrame);
					lastAppliedFrame = a_frame;
					if (t >= static_cast<double>(trajectory.EndMs()))
					{
						finished = true;
						SetStatus(ReplayStatus::kFinished);
					}
					break;
				case PoseApply::kNotReady:
					++skippedNotReady;
					break;
				case PoseApply::kWorldLeft:
					SetStatus(ReplayStatus::kWorldLeft);
					return false;
			}
			return true;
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

	void ReplaySession::Stop()
	{
		std::shared_ptr<void> subscription;
		{
			std::lock_guard lock(state_->mutex);
			if (state_->status == ReplayStatus::kRunning || state_->status == ReplayStatus::kFinished)
				state_->SetStatus(ReplayStatus::kStopped);
			subscription = std::move(state_->subscription);
		}
	}

	double ReplaySession::ElapsedMs() const
	{
		return state_->elapsedPublished.load(std::memory_order_relaxed);
	}

	ReplayStatus ReplaySession::Status() const
	{
		return state_->statusPublished.load(std::memory_order_relaxed);
	}

	json ReplaySession::Stats() const
	{
		std::lock_guard lock(state_->mutex);
		return json{
			{ "applied", state_->applied },
			{ "skippedNotReady", state_->skippedNotReady },
			{ "maxFrameGap", state_->maxFrameGap },
			{ "finished", state_->finished },
			{ "worldLeft", state_->status == ReplayStatus::kWorldLeft },
		};
	}
}
