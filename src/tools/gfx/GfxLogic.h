#pragma once

#include "Json.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dvb::tools::gfx
{
	inline constexpr int           kDefaultDepth = 2;
	inline constexpr int           kMaxDepth = 8;
	inline constexpr std::uint32_t kDefaultLimit = 500;
	// Display objects link back to parents, so depth alone is not a budget.
	inline constexpr int kMaxNodes = 20000;

	// Splits "_root.a.0.b" on dots. Empty segments are dropped, so a stray dot cannot address an empty member name.
	std::vector<std::string> SplitPath(const std::string& a_path);

	// True for a segment that reads as an array index; short enough that std::stoul cannot overflow.
	bool IsIndex(const std::string& a_segment);

	// Counts the values a read has emitted against a cap.
	struct Budget
	{
		int  nodes = 0;
		bool truncated = false;

		// True, and marks the read truncated, once a_max nodes are spent.
		bool Exhausted(int a_max)
		{
			if (nodes < a_max)
				return false;
			truncated = true;
			return true;
		}
	};

	// The optional `limit` argument: a_default when absent, nullopt unless it is an integer in 0..UINT32_MAX.
	std::optional<std::uint32_t> ReadLimit(const json& a_args, std::uint32_t a_default);
}
