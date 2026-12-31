#pragma once
#include "protospid/resolver/parameter.h"
#include "protospid/syntax.h"

#include <any>

namespace protospid
{
	/// A call in a resolved condition: each argument holds a value of the handler's parameter type, or a `slot`.
	struct bound_call
	{
		/// Which of the functions the condition was declared with.
		std::size_t function{};
		result      result_{};

		std::vector<std::any> arguments{};
		location              loc{};
		marks                 marked{};
	};

	/// A condition with its names looked up. A leaf is a number, a plain term, a call, or a value an expansion wrote.
	using condition = expression_tree<std::variant<double, term, bound_call, std::any>>;

	namespace detail
	{
		// ---------------------------------------------------------- conditions

		using binder = std::expected<std::any, std::string> (*)(const argument&);

		template <class T>
		std::expected<std::any, std::string> bind_value(const argument& value)
		{
			auto read = parameter<T>::resolve(value);
			if (!read)
				return std::unexpected(std::move(read.error()));
			return std::any{ std::move(*read) };
		}

		template <class List>
		struct binders;

		template <class... Ts>
		struct binders<type_list<Ts...>>
		{
			static std::span<const binder> get()
			{
				static const std::array<binder, sizeof...(Ts)> all{ &bind_value<Ts>... };
				return all;
			}
		};

		template <class Functions>
		struct binder_table;

		template <class... Fs>
		struct binder_table<functions<Fs...>>
		{
			static std::vector<std::span<const binder>> get()
			{
				return { binders<typename Fs::parameter_types>::get()... };
			}
		};

		/// Looks up the arguments of a condition as their handlers' parameter types. Every bad name is reported.
		condition bind_condition(const syntax_tree& tree, std::span<const std::span<const binder>> functions, file_context& context, bool& ok);
	}
}
