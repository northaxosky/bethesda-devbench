#include "GfxLogic.h"

#include <algorithm>
#include <cctype>
#include <limits>

namespace dvb::tools::gfx
{
	std::vector<std::string> SplitPath(const std::string& a_path)
	{
		std::vector<std::string> out;
		std::string              current;
		for (const char c : a_path)
		{
			if (c != '.')
			{
				current += c;
			}
			else if (!current.empty())
			{
				out.push_back(std::move(current));
				current.clear();
			}
		}
		if (!current.empty())
			out.push_back(std::move(current));
		return out;
	}

	bool IsIndex(const std::string& a_segment)
	{
		return !a_segment.empty() && a_segment.size() < 10 &&
		       std::ranges::all_of(a_segment, [](unsigned char a_char) { return std::isdigit(a_char) != 0; });
	}

	std::optional<std::uint32_t> ReadLimit(const json& a_args, std::uint32_t a_default)
	{
		const auto it = a_args.find("limit");
		if (it == a_args.end())
			return a_default;
		if (!it->is_number_integer() || (!it->is_number_unsigned() && it->get<std::int64_t>() < 0))
			return std::nullopt;
		const auto value = it->get<std::uint64_t>();
		return value <= std::numeric_limits<std::uint32_t>::max() ?
		           std::optional(static_cast<std::uint32_t>(value)) :
		           std::nullopt;
	}
}
