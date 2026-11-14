#include "tools/recording/ReplayTimeline.h"

#include <algorithm>
#include <charconv>
#include <limits>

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

	namespace
	{
		std::uint32_t ReadNumericId(const json& a_value)
		{
			if (!a_value.is_number_integer())
				return 0;
			const auto id = a_value.get<std::int64_t>();
			return id > 0 && id <= std::numeric_limits<std::uint32_t>::max() ?
			           static_cast<std::uint32_t>(id) :
			           0;
		}

		std::uint32_t ReadFormId(const json& a_object)
		{
			if (const auto id = a_object.find("formId"); id != a_object.end())
				if (const auto value = ReadNumericId(*id))
					return value;
			if (const auto hex = a_object.find("formIdHex");
				hex != a_object.end() && hex->is_string())
			{
				const auto& text = hex->get_ref<const std::string&>();
				std::uint32_t value = 0;
				const auto    digits = text.starts_with("0x") ? text.data() + 2 : text.data();
				const auto    end = text.data() + text.size();
				if (std::from_chars(digits, end, value, 16).ec == std::errc{})
					return value;
			}
			return 0;
		}
	}

	std::optional<SceneRef> ReadSceneRef(const json& a_scene)
	{
		if (!a_scene.is_object())
			return std::nullopt;
		SceneRef ref;
		ref.interior = a_scene.value("interior", false);
		if (const auto id = a_scene.find("worldspaceFormID"); id != a_scene.end())
			ref.worldspaceFormId = ReadNumericId(*id);
		if (ref.worldspaceFormId == 0)
			if (const auto worldspace = a_scene.find("worldspace");
				worldspace != a_scene.end() && worldspace->is_object())
				ref.worldspaceFormId = ReadFormId(*worldspace);
		return ref;
	}

	bool IsExteriorGridMove(const SceneRef& a_from, const SceneRef& a_to)
	{
		return !a_from.interior && !a_to.interior && a_from.worldspaceFormId != 0 &&
		       a_from.worldspaceFormId == a_to.worldspaceFormId;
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

	void ReplayTimeline::AppendTo(json& a_steps, bool a_interpolate)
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
			else if (!(a_interpolate && next.step.contains("pose")))
				a_steps.push_back(json{ { "wait", wait } });
		}
	}
}
