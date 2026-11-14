#include "tools/recording/ReplayTimeline.h"

#include <algorithm>
#include <cmath>

namespace dvb::tools::recording
{
	json TransitionStep(json a_target)
	{
		return json{
			{ "tool", "record" },
			{ "args",
				json{
					{ "action", "transition" },
					{ "target", std::move(a_target) },
				} },
		};
	}

	json TransitionWaitStep()
	{
		return json{
			{ "waitFor", "loadingMenuClosed" },
			{ "pollMs", 100 },
		};
	}

	json PlayerReadyStep()
	{
		return json{
			{ "waitUntil", "playerLoaded" },
			{ "pollMs", 100 },
		};
	}

	std::optional<SceneRef> ReadSceneRef(const json& a_scene)
	{
		if (!a_scene.is_object())
			return std::nullopt;
		SceneRef ref;
		ref.interior = a_scene.value("interior", false);
		ref.worldspaceFormId = a_scene.value("worldspaceFormID", std::uint32_t{ 0 });
		if (const auto anchor = a_scene.find("anchor");
			anchor != a_scene.end() && anchor->is_object())
		{
			const auto x = anchor->find("x");
			const auto y = anchor->find("y");
			if (x != anchor->end() && y != anchor->end() && x->is_number() && y->is_number())
				ref.position = PlanePosition{ x->get<double>(), y->get<double>() };
		}
		return ref;
	}

	bool IsExteriorGridMove(const SceneRef& a_from, const SceneRef& a_to)
	{
		if (a_from.interior || a_to.interior || a_from.worldspaceFormId == 0 ||
			a_from.worldspaceFormId != a_to.worldspaceFormId)
			return false;
		// Without both positions a teleport cannot be ruled out.
		if (!a_from.position || !a_to.position)
			return false;
		return std::hypot(a_to.position->x - a_from.position->x,
				   a_to.position->y - a_from.position->y) <= kExteriorCellUnits;
	}

	void ReplayTimeline::Push(std::int64_t a_atMs, json a_step, bool a_leads)
	{
		m_items.push_back({ a_atMs, m_items.size(), a_leads, std::move(a_step) });
	}

	void ReplayTimeline::Add(std::int64_t a_atMs, json a_step)
	{
		Push(a_atMs, std::move(a_step), false);
	}

	void ReplayTimeline::AddGameAction(
		std::int64_t a_atMs, std::string_view a_action, std::string_view a_name)
	{
		Push(a_atMs,
			json{
				{ "tool", "game" },
				{ "args", json{ { "action", a_action }, { "name", a_name } } },
			},
			false);
		if (a_action == "load")
		{
			Push(a_atMs, TransitionWaitStep(), false);
			Push(a_atMs, PlayerReadyStep(), false);
		}
	}

	void ReplayTimeline::AddCellTransition(std::int64_t a_atMs, json a_target)
	{
		Push(a_atMs, TransitionStep(std::move(a_target)), true);
		Push(a_atMs, TransitionWaitStep(), true);
		Push(a_atMs, PlayerReadyStep(), true);
	}

	std::int64_t ReplayTimeline::EndMs() const
	{
		std::int64_t end = 0;
		for (const auto& item : m_items)
			end = std::max(end, item.atMs);
		return end;
	}

	void ReplayTimeline::AppendTo(json& a_steps, bool a_smooth)
	{
		std::ranges::stable_sort(m_items, [](const Item& a_left, const Item& a_right) {
			if (a_left.atMs != a_right.atMs)
				return a_left.atMs < a_right.atMs;
			return a_left.leads && !a_right.leads;
		});
		for (std::size_t index = 0; index < m_items.size(); ++index)
		{
			auto& item = m_items[index];
			if (index == 0 && item.atMs > 0)
				a_steps.push_back(json{ { "wait", item.atMs } });
			if (item.step.contains("beforeWaitMs"))
			{
				const auto wait = item.step.at("beforeWaitMs");
				item.step.erase("beforeWaitMs");
				a_steps.push_back(json{ { "waitUntil", "noBlockingMenu" },
					{ "timeoutMs", 5000 }, { "pollMs", 100 } });
				a_steps.push_back(json{ { "assert", "noBlockingMenu" } });
				a_steps.push_back(json{ { "wait", wait } });
			}
			a_steps.push_back(std::move(item.step));
			if (index + 1 >= m_items.size())
				continue;
			const auto& next = m_items[index + 1];
			const auto  wait = std::max<std::int64_t>(0, next.atMs - item.atMs);
			if (wait <= 0)
				continue;
			auto& previous = a_steps.back();
			if (previous.contains("pose") && !previous.contains("wait"))
				previous["wait"] = wait;
			else if (!(a_smooth && next.step.contains("pose")))
				a_steps.push_back(json{ { "wait", wait } });
		}
	}
}
