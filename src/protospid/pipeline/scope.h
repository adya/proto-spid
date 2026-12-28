#pragma once
#include "protospid/pipeline/just.h"
#include "protospid/pipeline/stages.h"
#include "protospid/context.h"

namespace protospid
{
	/// Where a stage of a pipeline runs, in the order a pipeline moves through them.
	namespace scope
	{
		struct list;
		struct file;
		struct merge;
		struct report;

		namespace detail
		{
			/// What a range of items is made of; `void` for what is not a range.
			template <class Output>
			struct item_type
			{
				using type = void;
			};

			template <std::ranges::range Output>
			struct item_type<Output>
			{
				using type = std::ranges::range_value_t<Output>;
			};

			/// What a per-item stage is given: the context of the item, if the list stages made identifiable ones, or the plain file context.
			template <class Item>
			struct item_context_of
			{
				using type = file_context;
			};

			template <identifiable Item>
			struct item_context_of<Item>
			{
				using type = item_context<Item>;
			};

			/// What the first stage of the per-item scope is given: the item.
			template <class Item>
			struct item_input
			{
				using type = no_input;
			};

			template <class Item>
				requires(!std::is_void_v<Item>)
			struct item_input<Item>
			{
				using type = const Item&;
			};
		}

		/// Before the first stage.
		struct none
		{
			using base_context = no_input;
			using following = list;

			static constexpr std::size_t index = 0;
			static constexpr bool holds_stages = false;
			static constexpr bool reachable = false;
			static constexpr bool forwards_values = true;

			template <class Plan>
			using context = no_input;

			template <class Plan>
			using input = no_input;
		};

		/// Over the list of files.
		struct list
		{
			using base_context = list_context;
			using following = file;

			static constexpr std::size_t index = 1;
			static constexpr bool holds_stages = true;
			static constexpr bool reachable = true;
			static constexpr bool forwards_values = true;

			template <class Plan>
			using context = list_context;

			template <class Plan>
			using input = no_input;
		};

		/// On one file.
		struct file
		{
			using base_context = file_context;
			using following = merge;

			static constexpr std::size_t index = 2;
			static constexpr bool holds_stages = true;
			static constexpr bool reachable = true;
			static constexpr bool forwards_values = false;

			template <class Plan>
			using context = typename detail::item_context_of<typename detail::item_type<typename Plan::template at<list>::output>::type>::type;

			template <class Plan>
			using input = typename detail::item_input<typename detail::item_type<typename Plan::template at<list>::output>::type>::type;
		};

		/// Over the outputs of all files, merged into one.
		struct merge
		{
			using base_context = merged_context;
			using following = report;

			static constexpr std::size_t index = 3;
			static constexpr bool holds_stages = true;
			static constexpr bool reachable = true;
			static constexpr bool forwards_values = true;

			template <class Plan>
			using context = merged_context;

			template <class Plan>
			using input = std::vector<std::decay_t<typename Plan::template at<file>::output>>;
		};

		/// After everything else, with the finished report.
		struct report
		{
			using base_context = report_context;
			using following = none;

			static constexpr std::size_t index = 4;
			static constexpr bool holds_stages = true;
			static constexpr bool reachable = true;
			static constexpr bool forwards_values = true;

			template <class Plan>
			using context = report_context;

			template <class Plan>
			using input = typename Plan::template at<merge>::output;
		};

		/// How many scopes there are, `none` included.
		inline constexpr std::size_t count = report::index + 1;

		namespace detail
		{
			template <class Context, class... Scopes>
			struct of_context
			{
				using type = void;
			};

			template <class Context, class Head, class... Tail>
			struct of_context<Context, Head, Tail...>
			{
				using type = std::conditional_t<std::derived_from<Context, typename Head::base_context>, Head, typename of_context<Context, Tail...>::type>;
			};
		}

		/// One of the scopes a pipeline moves through, `none` included.
		template <class T>
		concept type = std::same_as<T, none> || std::same_as<T, list> || std::same_as<T, file> || std::same_as<T, merge> || std::same_as<T, report>;

		/// The scope a context belongs to; `void` for a context that is none of the four.
		template <class Context>
		using of = typename detail::of_context<Context, list, file, merge, report>::type;
	}
}
