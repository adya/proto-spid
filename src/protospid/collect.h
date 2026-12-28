#pragma once
#include "protospid/context.h"

namespace protospid
{
	namespace detail
	{
		/// What `gather` emits for a file output `T`: the items of the range `project` picks out of it, or what it picks if that isn't a range.
		template <class Projected, bool = std::ranges::range<Projected>>
		struct item_of
		{
			using type = Projected;
		};

		template <class Projected>
		struct item_of<Projected, true>
		{
			using type = std::ranges::range_value_t<Projected>;
		};

		template <class T, class Projection>
		using gathered_item = std::remove_cvref_t<typename item_of<std::invoke_result_t<const Projection&, T&&>>::type>;

		/// Calls `emit(item)` for each item of each file output's `project`ion, in load order: the items of a range, or the projection itself if it isn't one.
		template <class T, class Projection, class Emit>
		void gather(std::vector<T>& files, const Projection& project, Emit&& emit)
		{
			for (auto& file : files) {
				auto&& projected = std::invoke(project, std::move(file));
				if constexpr (std::ranges::range<decltype(projected)>) {
					for (auto&& item : projected)
						emit(std::move(item));
				} else {
					emit(std::move(projected));
				}
			}
		}
	}

	/// An all-files stage that gathers what every file gave into one list, in load order.
	/// Without a projection that is each file's output; with one, such as `collect{ &file_rules::rules }`, the items of the range it picks out of each file's output.
	template <class Projection = std::identity>
	struct collect
	{
		Projection project{};

		template <class T>
		auto operator()(std::vector<T> files, run_context&) const
		{
			using item = detail::gathered_item<T, Projection>;
			std::vector<item> items;
			detail::gather(files, project, [&](auto&& value) { items.push_back(std::move(value)); });
			return items;
		}
	};

	template <class Projection>
	collect(Projection) -> collect<Projection>;
}
