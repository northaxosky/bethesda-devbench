#pragma once

#include <functional>
#include <memory>

namespace dvb::fallout4::FrameTasks
{
	// F4SE permanent tasks cannot be removed, so one fans out to subscribers.
	std::shared_ptr<void> Subscribe(std::function<bool()> a_tick);
}
