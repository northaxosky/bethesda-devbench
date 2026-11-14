#include "InspectLogic.h"

#include <algorithm>
#include <tuple>

namespace dvb::tools::inspection
{
	std::vector<std::string> TraversalBudget::TruncatedBy() const
	{
		std::vector<std::string> out;
		if (m_nodesExhausted)
			out.emplace_back("nodes");
		if (m_outputExhausted)
			out.emplace_back("output");
		return out;
	}

	std::string ProviderSource(const json& a_descriptor)
	{
		if (a_descriptor.is_object())
		{
			const auto it = a_descriptor.find("source");
			if (it != a_descriptor.end() && it->is_string() && !it->get_ref<const std::string&>().empty())
				return it->get<std::string>();
		}
		return "extension";
	}

	json WithSource(json a_reading, std::string_view a_source)
	{
		if (!a_reading.is_object())
			a_reading = json{ { "reading", std::move(a_reading) } };
		a_reading["source"] = std::string(a_source);
		return a_reading;
	}

	void OrderScene(std::vector<SceneEntry>& a_entries)
	{
		std::stable_sort(a_entries.begin(), a_entries.end(), [](const SceneEntry& a, const SceneEntry& b) {
			if (a.distance.has_value() != b.distance.has_value())
				return a.distance.has_value();
			if (a.distance && *a.distance != *b.distance)
				return *a.distance < *b.distance;
			return std::tie(a.name, a.x, a.y, a.z) < std::tie(b.name, b.x, b.y, b.z);
		});
	}
}
