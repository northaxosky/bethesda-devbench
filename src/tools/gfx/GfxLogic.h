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

	// Splits "_root.a.0.b" on dots, dropping empty segments.
	std::vector<std::string> SplitPath(const std::string& a_path);

	// True for an array-index segment; short so stoul cannot overflow.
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

	// `limit` or a_default; nullopt unless an integer in 0..UINT32_MAX.
	std::optional<std::uint32_t> ReadLimit(const json& a_args, std::uint32_t a_default);
}
