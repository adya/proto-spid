#pragma once

namespace protospid
{
	/// A list of types. A stage names the values it reads from its context (`needs`) and the ones it puts there (`provides`) with it.
	template <class... Ts>
	struct type_list
	{};

	namespace detail
	{
		template <class T, class List>
		struct list_has : std::false_type
		{};

		template <class T, class... Ts>
		struct list_has<T, type_list<Ts...>> : std::bool_constant<(std::same_as<T, Ts> || ...)>
		{};

		template <class Needed, class Have>
		struct list_covers : std::false_type
		{};

		template <class... Needed, class Have>
		struct list_covers<type_list<Needed...>, Have> : std::bool_constant<(list_has<Needed, Have>::value && ...)>
		{};

		template <class A, class B>
		struct list_join;

		template <class... As, class... Bs>
		struct list_join<type_list<As...>, type_list<Bs...>>
		{
			using type = type_list<As..., Bs...>;
		};

		template <class T, class List>
		struct list_without;

		template <class T>
		struct list_without<T, type_list<>>
		{
			using type = type_list<>;
		};

		template <class T, class Head, class... Tail>
		struct list_without<T, type_list<Head, Tail...>>
		{
			using rest = typename list_without<T, type_list<Tail...>>::type;
			using type = std::conditional_t<std::same_as<T, Head>, rest, typename list_join<type_list<Head>, rest>::type>;
		};

		template <class Stage>
		struct stage_needs
		{
			using type = type_list<>;
		};

		template <class Stage>
			requires requires { typename Stage::needs; }
		struct stage_needs<Stage>
		{
			using type = typename Stage::needs;
		};

		template <class Stage>
		struct stage_provides
		{
			using type = type_list<>;
		};

		template <class Stage>
			requires requires { typename Stage::provides; }
		struct stage_provides<Stage>
		{
			using type = typename Stage::provides;
		};
	}

	/// What `Stage` reads from its context: its `needs`, none if it has no such member.
	template <class Stage>
	using needs_of = typename detail::stage_needs<Stage>::type;

	/// What `Stage` puts in its context: its `provides`, none if it has no such member.
	template <class Stage>
	using provides_of = typename detail::stage_provides<Stage>::type;
}
