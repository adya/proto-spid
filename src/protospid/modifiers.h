#pragma once
#include "protospid/lexer.h"

namespace protospid
{
	/// Where a modifier may be written.
	enum class side : std::uint8_t
	{
		before = 1,
		after = 2,
		either = 3
	};

	/// The kinds of thing a modifier may go on.
	enum class on : std::uint8_t
	{
		word = 1,
		number = 2,
		form_ref = 4,
		plugin = 8,
		ref = 16,
		/// Only after its `)`, and only if the function's handler takes `marks`.
		call = 32
	};

	constexpr on operator|(on a, on b) { return static_cast<on>(static_cast<std::uint8_t>(a) | static_cast<std::uint8_t>(b)); }

	/// The modifiers written on a term or a call: a bit for each, by its index among the declared ones.
	/// A handler gets those of its call by taking this as its last parameter.
	struct marks
	{
		std::uint32_t before{};
		std::uint32_t after{};

		bool any() const noexcept { return before != 0 || after != 0; }
	};

	/// A declared modifier as the expression reader knows it.
	struct modifier_info
	{
		lexer::token::type token{};
		side               side_{};
		on                 kinds{};
	};

	/// A character a mod puts on terms or calls, given no meaning here. `Key` is the mod's value for it.
	template <auto Key, lexer::token::type Token, side Side, on Kinds>
	struct modifier
	{
		static_assert(Token == lexer::token::asterisk || Token == lexer::token::percent || Token == lexer::token::exclamation,
			"a modifier is a token the grammar doesn't use: '*', '%' or '!'");

		static constexpr auto          key = Key;
		static constexpr modifier_info info{ Token, Side, Kinds };
	};

	/// The modifiers of a mod.
	template <class... Modifiers>
	struct modifiers
	{
		static constexpr std::array<modifier_info, sizeof...(Modifiers)> table{ Modifiers::info... };

		/// Whether `value`, a `term`, a `call` or `marks`, has the modifier `key` before it.
		template <class T, class K>
		static constexpr bool before(const T& value, K key)
		{
			return (marks_of(value).before & bit(key)) != 0;
		}

		/// Whether `value` has the modifier `key` after it.
		template <class T, class K>
		static constexpr bool after(const T& value, K key)
		{
			return (marks_of(value).after & bit(key)) != 0;
		}

	private:
		template <class T>
		static constexpr const marks& marks_of(const T& value)
		{
			if constexpr (std::same_as<T, marks>)
				return value;
			else
				return value.marked;
		}

		template <class K>
		static constexpr std::uint32_t bit(K key)
		{
			std::uint32_t found = 0;
			std::uint32_t current = 1;
			const auto    add = [&]<class M>(std::type_identity<M>) {
				if constexpr (std::same_as<std::remove_cv_t<decltype(M::key)>, K>) {
					if (M::key == key)
						found |= current;
				}
				current <<= 1;
			};
			(add(std::type_identity<Modifiers>{}), ...);
			return found;
		}

		static constexpr bool unique_tokens()
		{
			for (std::size_t i = 0; i < table.size(); ++i) {
				for (std::size_t j = i + 1; j < table.size(); ++j) {
					if (table[i].token == table[j].token)
						return false;
				}
			}
			return true;
		}

		static_assert(unique_tokens(), "two modifiers are written the same");
		static_assert(sizeof...(Modifiers) <= 32, "a mod has at most 32 modifiers");
	};
}
