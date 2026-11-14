#pragma once

#include "ToolRegistry.h"
#include "tools/gfx/GfxLogic.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace dvb::tools::gfx
{
	inline constexpr std::size_t kMaxBatch = 64;

	// One open menu's Scaleform movie; only valid inside the task that produced it.
	// Paths are already split: the first segment is a root the movie resolves itself.
	class GfxMovie
	{
	public:
		virtual ~GfxMovie() = default;

		virtual json Get(const std::vector<std::string>& a_path, int a_depth,
			std::uint32_t a_limit, Budget& a_budget) = 0;
		// a_path has at least two segments: the leaf is set on its parent.
		virtual void Set(const std::vector<std::string>& a_path, const json& a_value) = 0;
		virtual json Call(const std::vector<std::string>& a_path, const json& a_args,
			int a_depth, std::uint32_t a_limit, Budget& a_budget) = 0;
	};

	struct GfxBackend
	{
		std::string              gameName = "game";
		std::vector<std::string> exampleMenus;
		// Runs a_body on the UI queue with the movie of the open menu a_menu.
		// Unset where the adapter has no Scaleform access.
		std::function<json(const std::string& a_menu, std::function<json(GfxMovie&)> a_body)> withMovie;
	};

	ToolDescriptor BuildGfxDescriptor(const GfxBackend* a_backend = nullptr);
	void           RegisterGfxTool(
		ToolRegistry& a_registry, bool a_allowControlActions, GfxBackend a_backend);
}
