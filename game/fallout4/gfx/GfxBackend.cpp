#include "GfxBackend.h"

#include "MainThread.h"
#include "game/fallout4/Runtime.h"

#include <string>
#include <vector>

namespace dvb::fallout4
{
	namespace
	{
		using Scaleform::GFx::Value;
		using tools::gfx::Budget;
		using tools::gfx::IsIndex;
		using tools::gfx::kMaxNodes;

		constexpr std::string_view kFeature = "gfx menu access";
		constexpr auto             kTaskTimeout = std::chrono::milliseconds(5000);

		json ToJson(const Value& a_value, int a_depth, std::uint32_t a_limit, Budget& a_budget)
		{
			using Type = Value::ValueType;
			if (a_budget.Exhausted(kMaxNodes))
				return "<node limit>";
			++a_budget.nodes;
			switch (a_value.GetType())
			{
				case Type::kBoolean:
					return a_value.GetBoolean();
				case Type::kInt:
					return a_value.GetInt();
				case Type::kUInt:
					return a_value.GetUInt();
				case Type::kNumber:
					return a_value.GetNumber();
				case Type::kString:
					return a_value.GetString() ? a_value.GetString() : "";
				case Type::kStringW:
					return "<wstring>";
				case Type::kUndefined:
					return "<undefined>";
				case Type::kArray:
				{
					const auto size = a_value.GetArraySize();
					if (a_depth <= 0)
					{
						a_budget.truncated = true;
						return std::format("<array {}>", size);
					}
					a_budget.truncated |= size > a_limit;
					json out = json::array();
					for (std::uint32_t i = 0; i < size && i < a_limit; ++i)
					{
						if (a_budget.Exhausted(kMaxNodes))
							break;
						Value item;
						a_value.GetElement(i, &item);
						out.push_back(ToJson(item, a_depth - 1, a_limit, a_budget));
					}
					return out;
				}
				case Type::kObject:
				case Type::kDisplayObject:
				{
					if (a_depth <= 0)
					{
						a_budget.truncated = true;
						return "<object>";
					}
					json out = json::object();
					// Methods arrive as objects with no members and print as {}.
					a_value.VisitMembers([&](const char* a_name, const Value& a_member) {
						if (!a_budget.Exhausted(kMaxNodes))
							out[a_name] = ToJson(a_member, a_depth - 1, a_limit, a_budget);
					});
					return out;
				}
				default:
					return nullptr;
			}
		}

		// Strings stay borrowed from a_value, which must outlive every use of a_out.
		void FromJson(Scaleform::GFx::Movie& a_movie, const json& a_value, Value& a_out)
		{
			if (a_value.is_boolean())
			{
				a_out = a_value.get<bool>();
			}
			else if (a_value.is_number())
			{
				a_out = a_value.get<double>();
			}
			else if (a_value.is_string())
			{
				a_out = a_value.get_ref<const std::string&>().c_str();
			}
			else if (a_value.is_array())
			{
				a_movie.CreateArray(&a_out);
				for (const auto& item : a_value)
				{
					Value element;
					FromJson(a_movie, item, element);
					a_out.PushBack(element);
				}
			}
			else if (a_value.is_object())
			{
				a_movie.CreateObject(&a_out);
				for (const auto& [name, item] : a_value.items())
				{
					Value member;
					FromJson(a_movie, item, member);
					a_out.SetMember(name, member);
				}
			}
			else
			{
				a_out = nullptr;
			}
		}

		bool Step(const Value& a_from, const std::string& a_segment, Value& a_to)
		{
			if (a_from.IsArray() && IsIndex(a_segment))
				return a_from.GetElement(static_cast<std::uint32_t>(std::stoul(a_segment)), &a_to);
			return a_from.GetMember(a_segment, &a_to);
		}

		// Walks a_count segments. The first is a root the movie resolves itself: _root, _global, or a timeline variable.
		// Value only asserts its type, so every step checks IsObject: a member lookup on a number crashes in release.
		void Resolve(Scaleform::GFx::Movie& a_movie, const std::vector<std::string>& a_segments,
			std::size_t a_count, Value& a_out)
		{
			if (!a_movie.GetVariable(&a_out, a_segments[0].c_str()))
				throw ToolError(404, "root not found: " + a_segments[0]);
			for (std::size_t i = 1; i < a_count; ++i)
			{
				if (!a_out.IsObject())
					throw ToolError(400, "not an object: " + a_segments[i - 1]);
				Value next;
				if (!Step(a_out, a_segments[i], next))
					throw ToolError(404, "member not found: " + a_segments[i]);
				a_out = std::move(next);
			}
		}

		class Movie final : public tools::gfx::GfxMovie
		{
		public:
			explicit Movie(Scaleform::GFx::Movie& a_movie) :
				movie_(a_movie)
			{}

			json Get(const std::vector<std::string>& a_path, int a_depth,
				std::uint32_t a_limit, Budget& a_budget) override
			{
				Value value;
				Resolve(movie_, a_path, a_path.size(), value);
				return ToJson(value, a_depth, a_limit, a_budget);
			}

			void Set(const std::vector<std::string>& a_path, const json& a_value) override
			{
				Value       parent = ResolveParent(a_path);
				const auto& leaf = a_path.back();
				Value       value;
				FromJson(movie_, a_value, value);
				const bool done = parent.IsArray() && IsIndex(leaf) ?
				                      parent.SetElement(static_cast<std::uint32_t>(std::stoul(leaf)), value) :
				                      parent.SetMember(leaf, value);
				if (!done)
					throw ToolError(422, "set failed: " + leaf);
			}

			json Call(const std::vector<std::string>& a_path, const json& a_args,
				int a_depth, std::uint32_t a_limit, Budget& a_budget) override
			{
				Value              parent = ResolveParent(a_path);
				const auto&        leaf = a_path.back();
				std::vector<Value> args;
				args.reserve(a_args.size());
				for (const auto& arg : a_args)
					FromJson(movie_, arg, args.emplace_back());
				Value result;
				if (!parent.Invoke(leaf.c_str(), &result, args.data(), args.size()))
					throw ToolError(422, "call failed: " + leaf);
				return ToJson(result, a_depth, a_limit, a_budget);
			}

		private:
			Value ResolveParent(const std::vector<std::string>& a_path)
			{
				Value parent;
				Resolve(movie_, a_path, a_path.size() - 1, parent);
				if (!parent.IsObject())
					throw ToolError(400, "not an object: " + a_path[a_path.size() - 2]);
				return parent;
			}

			Scaleform::GFx::Movie& movie_;
		};

		json WithMovie(
			const std::string& a_menu, std::function<json(tools::gfx::GfxMovie&)> a_body)
		{
			RequireSupportedRuntime(kFeature);
			// The task owns the menu name and body: one that overruns the timeout finishes later.
			return MainThread::RunAndWait(
				[menu = a_menu, body = std::move(a_body)]() -> json {
					const auto ui = RE::UI::GetSingleton();
					if (!ui)
						throw ToolError(409, "UI not ready");
					// Scaleform::Ptr copy from the engine's own accessor, dropped with this task.
					const auto instance = ui->GetMenu(RE::BSFixedString(menu.c_str()));
					if (!instance || !instance->OnStack() || !instance->uiMovie)
						throw ToolError(404, "menu not open: " + menu);
					Movie movie{ *instance->uiMovie };
					return body(movie);
				},
				kTaskTimeout, nullptr, MainThread::Queue::kUi);
		}
	}

	tools::gfx::GfxBackend MakeGfxBackend()
	{
		return tools::gfx::GfxBackend{
			.withMovie = &WithMovie,
		};
	}
}
