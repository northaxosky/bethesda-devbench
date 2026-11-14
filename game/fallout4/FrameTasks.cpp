#include "FrameTasks.h"

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <vector>

namespace dvb::fallout4::FrameTasks
{
	namespace
	{
		struct Entry
		{
			std::uint64_t                       id;
			std::shared_ptr<std::function<bool()>> tick;
		};

		struct Registry
		{
			std::mutex         mutex;
			std::vector<Entry> entries;
			std::uint64_t      nextId = 1;
			bool               installed = false;
		};

		Registry g_registry;

		void Remove(std::uint64_t a_id)
		{
			const std::lock_guard lock{ g_registry.mutex };
			std::erase_if(g_registry.entries, [a_id](const Entry& a_entry) { return a_entry.id == a_id; });
		}

		void Run()
		{
			std::vector<Entry> snapshot;
			{
				const std::lock_guard lock{ g_registry.mutex };
				snapshot = g_registry.entries;
			}
			for (const auto& entry : snapshot)
			{
				bool keep = false;
				try
				{
					keep = (*entry.tick)();
				}
				catch (...)
				{}
				if (!keep)
					Remove(entry.id);
			}
		}
	}

	std::shared_ptr<void> Subscribe(std::function<bool()> a_tick)
	{
		const std::lock_guard lock{ g_registry.mutex };
		if (!g_registry.installed)
		{
			const auto tasks = F4SE::GetTaskInterface();
			if (!tasks)
				return nullptr;
			tasks->AddTaskPermanent(&Run);
			g_registry.installed = true;
		}
		const auto id = g_registry.nextId++;
		g_registry.entries.push_back({ id, std::make_shared<std::function<bool()>>(std::move(a_tick)) });
		return std::shared_ptr<void>(new std::uint64_t(id), [](void* a_id) {
			const auto* id = static_cast<std::uint64_t*>(a_id);
			Remove(*id);
			delete id;
		});
	}
}
