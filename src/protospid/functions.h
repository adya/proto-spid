#pragma once
#include "protospid/expression.h"
#include "protospid/type_list.h"
#include "protospid/utils.h"

namespace protospid
{
	/// A string that can be a template argument.
	template <std::size_t N>
	struct fixed_string
	{
		char data[N]{};

		constexpr fixed_string(const char (&text)[N]) { std::copy_n(text, N, data); }

		constexpr std::string_view view() const noexcept { return { data, N - 1 }; }
	};

	namespace detail
	{
		/// The parts of a handler: `Result handler(Context, Params...)`.
		template <class Handler>
		struct signature;

		/// The parameters that are arguments: all of them, without a last `marks`.
		template <class Arguments, class... Params>
		struct arguments_of
		{
			using types = Arguments;
			static constexpr bool takes_marks = false;
		};

		template <class... Arguments, class Head, class... Tail>
		struct arguments_of<type_list<Arguments...>, Head, Tail...> : arguments_of<type_list<Arguments..., Head>, Tail...>
		{};

		template <class... Arguments>
		struct arguments_of<type_list<Arguments...>, marks>
		{
			using types = type_list<Arguments...>;
			static constexpr bool takes_marks = true;
		};

		template <class List>
		inline constexpr std::size_t length = 0;

		template <class... Ts>
		inline constexpr std::size_t length<type_list<Ts...>> = sizeof...(Ts);

		template <class Result, class Context, class... Params>
		struct signature<Result (*)(Context, Params...)>
		{
			using result_type = Result;
			using context_type = Context;
			using arguments = arguments_of<type_list<>, std::remove_cvref_t<Params>...>;
			using parameter_types = typename arguments::types;
			static constexpr std::size_t count = length<parameter_types>;
			static constexpr bool        takes_marks = arguments::takes_marks;
		};

		template <class Result, class Context, class... Params>
		struct signature<Result (*)(Context, Params...) noexcept> : signature<Result (*)(Context, Params...)>
		{};

		template <class T>
		concept list_of_numbers = std::ranges::range<T> && std::is_arithmetic_v<std::ranges::range_value_t<T>>;

		template <class T>
		consteval result result_of()
		{
			if constexpr (std::same_as<T, bool>) {
				return result::yes_no;
			} else if constexpr (std::is_arithmetic_v<T>) {
				return result::number;
			} else {
				static_assert(list_of_numbers<T>, "a handler returns bool, a number or a range of numbers");
				return result::list;
			}
		}
	}

	/// One version of a mod's function, implemented by `Handler`: `Result handler(Context, Params...)`.
	/// The result type says how a call can be used, and the parameters after the context are its arguments, but for a last `marks`.
	template <fixed_string Name, auto Handler>
	struct function
	{
		using signature = detail::signature<decltype(Handler)>;
		using result_type = typename signature::result_type;
		using context_type = typename signature::context_type;
		using parameter_types = typename signature::parameter_types;

		static constexpr function_info info{ Name.view(), detail::result_of<result_type>(), signature::count, signature::takes_marks };
	};

	/// The functions of a mod. A name may have several versions that differ in what they give or in how many arguments they take.
	/// A `call::function` indexes `table`.
	template <class First, class... Rest>
	struct functions
	{
		using context_type = typename First::context_type;

		static constexpr std::array<function_info, 1 + sizeof...(Rest)> table{ First::info, Rest::info... };

	private:
		static constexpr bool unique()
		{
			for (std::size_t i = 0; i < table.size(); ++i) {
				for (std::size_t j = i + 1; j < table.size(); ++j) {
					if (table[i].result_ == table[j].result_ && table[i].parameters == table[j].parameters && utils::iequals(table[i].name, table[j].name))
						return false;
				}
			}
			return true;
		}

		static_assert(unique(), "a function is declared twice with the same name, result and number of parameters");
		static_assert((std::same_as<context_type, typename Rest::context_type> && ...), "the handlers of a mod take the same context");
	};
}
