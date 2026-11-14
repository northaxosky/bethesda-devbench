#include "GfxTool.h"

#include "tools/ToolPermissions.h"

#include <algorithm>
#include <memory>

namespace dvb::tools::gfx
{
	namespace
	{
		std::string TextMember(const json& a_object, std::string_view a_name)
		{
			const auto it = a_object.find(a_name);
			return it != a_object.end() && it->is_string() ? it->get<std::string>() : std::string{};
		}

		int ReadDepth(const json& a_args)
		{
			const auto it = a_args.find("depth");
			if (it == a_args.end())
				return kDefaultDepth;
			if (!it->is_number_integer())
				throw ToolError(400, "depth must be an integer");
			return static_cast<int>(std::clamp<std::int64_t>(it->get<std::int64_t>(), 0, kMaxDepth));
		}

		json RunOne(GfxMovie& a_movie, const json& a_args)
		{
			if (!a_args.is_object())
				throw ToolError(400, "each gfx operation must be an object");
			const auto op = TextMember(a_args, "op");
			const auto path = SplitPath(TextMember(a_args, "path"));
			if (op == "batch")
				throw ToolError(400, "batch cannot be nested");
			if (op != "get" && op != "set" && op != "call")
				throw ToolError(400, "op must be get, set, call or batch");
			if (path.empty())
				throw ToolError(400, "path is required");
			Budget budget;

			if (op == "get")
			{
				const int  depth = ReadDepth(a_args);
				const auto limit = ReadLimit(a_args, kDefaultLimit);
				if (!limit)
					throw ToolError(400, "limit must be an integer from 0 to 4294967295");
				json value = a_movie.Get(path, depth, *limit, budget);
				return json{
					{ "ok", true },
					{ "value", std::move(value) },
					{ "nodes", budget.nodes },
					{ "truncated", budget.truncated },
				};
			}

			if (path.size() < 2)
				throw ToolError(400, "set and call need a path with at least two segments");

			if (op == "set")
			{
				const auto value = a_args.find("value");
				if (value == a_args.end())
					throw ToolError(400, "set needs a value");
				a_movie.Set(path, *value);
				return json{ { "ok", true } };
			}

			const auto args = a_args.find("args");
			if (args != a_args.end() && !args->is_array())
				throw ToolError(400, "args must be an array");
			json value = a_movie.Call(
				path, args != a_args.end() ? *args : json::array(), kDefaultDepth, kDefaultLimit, budget);
			return json{ { "ok", true }, { "value", std::move(value) } };
		}

		json Run(GfxMovie& a_movie, const json& a_args)
		{
			if (TextMember(a_args, "op") != "batch")
				return RunOne(a_movie, a_args);

			// One UI task, so steps cannot interleave with a frame.
			const auto ops = a_args.find("ops");
			if (ops == a_args.end() || !ops->is_array() || ops->empty() || ops->size() > kMaxBatch)
				throw ToolError(
					400, std::format("batch needs an ops array of 1 to {} steps", kMaxBatch));
			json results = json::array();
			for (const auto& step : *ops)
			{
				try
				{
					results.push_back(RunOne(a_movie, step));
				}
				catch (const std::exception& a_error)
				{
					// Earlier steps acted; the reply keeps their results.
					return json{
						{ "ok", false },
						{ "error", a_error.what() },
						{ "failedIndex", results.size() },
						{ "results", std::move(results) },
					};
				}
			}
			return json{ { "ok", true }, { "results", std::move(results) } };
		}

		bool Mutates(const json& a_step)
		{
			const auto op = TextMember(a_step, "op");
			return op == "set" || op == "call";
		}

		bool MutatesAny(const json& a_args)
		{
			if (Mutates(a_args))
				return true;
			const auto ops = a_args.find("ops");
			return ops != a_args.end() && ops->is_array() &&
			       std::ranges::any_of(*ops, [](const json& a_step) {
					   return a_step.is_object() && Mutates(a_step);
				   });
		}

		json HandleGfx(const json& a_args, bool a_allowControlActions, const GfxBackend& a_backend)
		{
			if (!a_args.is_object())
				throw ToolError(400, "gfx arguments must be an object");
			const auto menu = TextMember(a_args, "menu");
			if (menu.empty())
				throw ToolError(400, "menu is required");
			if (!a_backend.withMovie)
				throw ToolError(503,
					std::format("gfx menu access is not supported on {}", a_backend.gameName));
			if (MutatesAny(a_args))
				RequireToolPermission(a_allowControlActions, ToolPermission::kControlActions);
			// The task owns its args: it can outlive the timeout.
			return a_backend.withMovie(menu, [args = a_args](GfxMovie& a_movie) {
				return Run(a_movie, args);
			});
		}
	}

	void ApplyGameProfile(GfxBackend& a_backend, const GameProfile& a_profile)
	{
		a_backend.gameName = a_profile.displayName;
		a_backend.exampleMenus = KnownMenus(a_profile);
		a_backend.supported = a_profile.family == GameFamily::kFallout4;
	}

	ToolDescriptor BuildGfxDescriptor(const GfxBackend* a_backend)
	{
		const GfxBackend fallback;
		const auto&      backend = a_backend ? *a_backend : fallback;
		std::string      examples;
		for (const auto& name : backend.exampleMenus)
			examples += (examples.empty() ? "" : ", ") + name;

		ToolDescriptor descriptor;
		descriptor.name = "gfx";
		descriptor.description =
			(backend.supported ? "" : "Fallout 4 only: every call replies 503 on " + backend.gameName + ". ") +
			"Read, set or call anything inside an open " + (backend.supported ? backend.gameName : "Fallout 4") +
			" Scaleform (Flash) menu, such as the HUD or a mod's menu, by a dotted path from _root to "
			"ActionScript 3 members, e.g. _root.Menu_mc.alpha. Numbers in a path index arrays. op='get' reads a value (`truncated` is true when "
			"the limit, the depth or the node budget cut the result; methods read as {}), 'set' writes "
			"`value`, 'call' invokes a function with `args`. 'batch' runs `ops` in one UI task and stops "
			"at the first failure, returning `failedIndex`. set and call (and any batch holding one) "
			"require allowControlActions=true; they act on the live menu with no safety net, and a "
			"native function given a wrong argument type can crash the game. Open menu names come from "
			"menu action='list'.";
		descriptor.inputSchema = json{
			{ "type", "object" },
			{ "required", json::array({ "op", "menu" }) },
			{ "properties",
				json{
					{ "op", json{ { "type", "string" }, { "enum", json::array({ "get", "set", "call", "batch" }) } } },
					{ "menu", json{ { "type", "string" }, { "description", examples.empty() ? "Open menu name" : "Open menu name, for example " + examples } } },
					{ "path", json{ { "type", "string" }, { "description", "Dotted path from _root to ActionScript 3 members, e.g. _root.Menu_mc.alpha" } } },
					{ "depth", json{ { "type", "integer" }, { "description", "get: levels to expand; default 2, maximum 8" } } },
					{ "limit", json{ { "type", "integer" }, { "description", "get: array items, 0 to 4294967295; default 500" } } },
					{ "value", json{ { "description", "set: the new value" } } },
					{ "args", json{ { "type", "array" }, { "description", "call: arguments; objects allowed" } } },
					{ "ops", json{ { "type", "array" }, { "items", json{ { "type", "object" } } }, { "description", "batch: up to 64 steps of op, path, value, args, depth, limit" } } },
				} },
		};
		return descriptor;
	}

	void RegisterGfxTool(
		ToolRegistry& a_registry, bool a_allowControlActions, GfxBackend a_backend)
	{
		auto backend = std::make_shared<GfxBackend>(std::move(a_backend));
		a_registry.Register(BuildGfxDescriptor(backend.get()),
			[a_allowControlActions, backend](const json& a_args, const ToolContext&) {
				return HandleGfx(a_args, a_allowControlActions, *backend);
			});
	}
}
