#include "MousePointer.h"

#include "MainThread.h"
#include "game/fallout4/Runtime.h"

#include <cmath>

namespace dvb::fallout4
{
	namespace
	{
		constexpr std::string_view kFeature = "mouse pointer";

		// The cursor lives in the engine's singleton storage for the whole session.
		RE::MenuCursor& RequireCursor()
		{
			const auto cursor = RE::MenuCursor::GetSingleton();
			if (!cursor)
				throw ToolError(503, "MenuCursor is unavailable");
			return *cursor;
		}

		// The engine maps these cursor coordinates straight to window client pixels, and
		// bounds them to the screen size at init, so the bounds double as the client size.
		json CursorState(const RE::MenuCursor& a_cursor)
		{
			return json{
				{ "device", "mouse" },
				{ "menuCursor",
					json{
						{ "x", a_cursor.cursorPosX },
						{ "y", a_cursor.cursorPosY },
						{ "minX", a_cursor.minCursorX },
						{ "minY", a_cursor.minCursorY },
						{ "maxX", a_cursor.maxCursorX },
						{ "maxY", a_cursor.maxCursorY },
						{ "registeredCursors", a_cursor.registeredCursors },
					} },
			};
		}
	}

	json MousePointerStatus()
	{
		RequireSupportedRuntime(kFeature);
		return MainThread::RunAndWait([]() -> json {
			return CursorState(RequireCursor());
		});
	}

	json MoveMousePointer(tools::input::PointerPosition a_target)
	{
		RequireSupportedRuntime(kFeature);
		return MainThread::RunAndWait([a_target]() -> json {
			auto& cursor = RequireCursor();
			if (a_target.x >= cursor.maxCursorX || a_target.y >= cursor.maxCursorY ||
				a_target.x < cursor.minCursorX || a_target.y < cursor.minCursorY)
				throw ToolError(400,
					std::format("({}, {}) is outside the {}x{} cursor area", a_target.x,
						a_target.y, cursor.maxCursorX - cursor.minCursorX,
						cursor.maxCursorY - cursor.minCursorY));

			// The engine's own handler for a mouse move: it clamps to the cursor
			// constraints, stores the position and tells the top menu's Scaleform movie.
			RE::CursorMoveEvent event;
			event.device = RE::INPUT_DEVICE::kMouse;
			event.eventType = RE::INPUT_EVENT_TYPE::kCursorMove;
			event.cursorPosX = static_cast<std::int32_t>(std::lround(a_target.x));
			event.cursorPosY = static_cast<std::int32_t>(std::lround(a_target.y));
			static_cast<RE::BSInputEventUser&>(cursor).OnCursorMoveEvent(&event);

			auto state = CursorState(cursor);
			state["action"] = "move";
			state["requested"] = json{ { "x", a_target.x }, { "y", a_target.y } };
			return state;
		});
	}
}
