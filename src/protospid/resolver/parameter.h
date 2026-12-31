#pragma once
#include "protospid/expression.h"

namespace protospid
{
	/// How a value of type `T` is read: `static std::expected<T, std::string> resolve(const argument&)`, where the error says what is wrong.
	/// Numbers, `bool`, `std::string` and variants are built in. A mod specializes it for its own types, forms included.
	template <class T>
	struct parameter;

	namespace detail
	{
		/// The text of the terms an argument is made of.
		std::string written(const argument& value);

		/// The argument if it is one term, or nothing.
		const term* single(const argument& value);

		/// A whole number: a plain one, or a bare `0x...`.
		std::optional<std::int64_t> integer(const term& value);

		/// A plain or decimal number.
		std::optional<double> number(const term& value);
	}

	template <class T>
		requires(std::is_integral_v<T> && !std::same_as<T, bool>)
	struct parameter<T>
	{
		static std::expected<T, std::string> resolve(const argument& value)
		{
			const auto* t = detail::single(value);
			const auto  read = t ? detail::integer(*t) : std::nullopt;
			if (!read || !std::in_range<T>(*read))
				return std::unexpected(std::format("Expected a whole number{}, got '{}'", std::is_unsigned_v<T> ? " of at least 0" : "", detail::written(value)));
			return static_cast<T>(*read);
		}
	};

	template <std::floating_point T>
	struct parameter<T>
	{
		static std::expected<T, std::string> resolve(const argument& value)
		{
			const auto* t = detail::single(value);
			const auto  read = t ? detail::number(*t) : std::nullopt;
			if (!read)
				return std::unexpected(std::format("Expected a number, got '{}'", detail::written(value)));
			return static_cast<T>(*read);
		}
	};

	template <>
	struct parameter<bool>
	{
		static std::expected<bool, std::string> resolve(const argument& value);
	};

	template <>
	struct parameter<std::string>
	{
		static std::expected<std::string, std::string> resolve(const argument& value);
	};

	/// The first of `Ts` that reads the value.
	template <class First, class... Rest>
	struct parameter<std::variant<First, Rest...>>
	{
		using value_type = std::variant<First, Rest...>;

		static std::expected<value_type, std::string> resolve(const argument& value)
		{
			std::optional<value_type> found;
			std::string               error;
			const auto                attempt = [&]<class T>(std::type_identity<T>) {
				auto read = parameter<T>::resolve(value);
				if (read)
					found.emplace(std::in_place_type<T>, std::move(*read));
				else if (error.empty())
					error = std::move(read.error());
				return found.has_value();
			};
			if (attempt(std::type_identity<First>{}) || (attempt(std::type_identity<Rest>{}) || ...))
				return std::move(*found);
			return std::unexpected(std::move(error));
		}
	};
}
