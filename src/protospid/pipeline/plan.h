#pragma once
#include "protospid/pipeline/scope.h"

namespace protospid::detail
{
	/// No stages yet: the scope is one the pipeline has not reached.
	struct unset
	{
		using context_type = no_input;
		using output = no_input;
	};

	/// The whole plan of a pipeline: the stages of each of its scopes, one slot per scope at the scope's `index`.
	template <class... Slots>
	class plan
	{
		static_assert(sizeof...(Slots) == scope::count, "a plan has a slot for every scope");

	public:
		plan() = default;

		explicit plan(Slots... slots) :
			slots_(std::move(slots)...) {}

		template <class S>
		using at = std::tuple_element_t<S::index, std::tuple<Slots...>>;

		template <class S>
		auto& get() noexcept
		{
			return std::get<S::index>(slots_);
		}

		/// The same plan with the stages of scope `S` replaced.
		template <class S, class N>
		auto with(N stages) &&
		{
			return replace<S>(std::move(stages), std::make_index_sequence<scope::count>{});
		}

	private:
		std::tuple<Slots...> slots_;

		template <class S, class N, std::size_t... I>
		auto replace(N stages, std::index_sequence<I...>)
		{
			auto pick = [&]<std::size_t Slot>() -> decltype(auto) {
				if constexpr (Slot == S::index)
					return std::move(stages);
				else
					return std::move(std::get<Slot>(slots_));
			};
			return plan<std::conditional_t<I == S::index, N, Slots>...>{ pick.template operator()<I>()... };
		}
	};

	using no_plan = plan<unset, unset, unset, unset, unset>;
}
