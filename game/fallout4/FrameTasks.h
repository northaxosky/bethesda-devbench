#pragma once

#include <functional>
#include <memory>

namespace dvb::fallout4::FrameTasks
{
	// Runs a_tick on the main thread once per frame until it returns false or the handle
	// drops. F4SE permanent tasks cannot be removed, so one fans out to every subscriber.
	// Null when the task interface is unavailable.
	std::shared_ptr<void> Subscribe(std::function<bool()> a_tick);
}
