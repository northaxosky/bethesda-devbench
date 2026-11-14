#pragma once

#include "Json.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace dvb::tools::recording
{
	json TransitionStep(json a_target);
	json TransitionWaitStep();
	json PlayerReadyStep();

	// Where the player is, as far as telling a grid move from a transition.
	struct SceneRef
	{
		bool          interior = false;
		std::uint32_t worldspaceFormId = 0;
	};

	// Reads a recorded scene target (cell event or meta); empty when untyped.
	std::optional<SceneRef> ReadSceneRef(const json& a_scene);

	// Walking between exterior cells of one worldspace is not a transition.
	[[nodiscard]] bool IsExteriorGridMove(const SceneRef& a_from, const SceneRef& a_to);

	// Recorded items on the recording's clock, turned into scenario steps.
	class ReplayTimeline
	{
	public:
		// A recorded step or event at a_atMs; order breaks ties.
		void Add(std::int64_t a_atMs, json a_step);

		// save/load; a load waits out the loading screen like a cell transition.
		void AddGameAction(std::int64_t a_atMs, std::string_view a_action, std::string_view a_name);

		void AddCellTransition(std::int64_t a_atMs, json a_target);

		// Steps in clock order. With a_interpolate the pose driver spends the
		// gap before a pose step, so no wall wait is emitted for it.
		void AppendTo(json& a_steps, bool a_interpolate);

		[[nodiscard]] std::int64_t EndMs() const;
		[[nodiscard]] bool         Empty() const { return m_items.empty(); }

	private:
		struct Item
		{
			std::int64_t atMs = 0;
			std::size_t  order = 0;
			// A transition outranks a pose sharing its time.
			bool         leads = false;
			json         step;
		};

		void Push(std::int64_t a_atMs, json a_step, bool a_leads);

		std::vector<Item> m_items;
	};
}
