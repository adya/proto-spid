#pragma once
#include "protospid/context.h"
#include "protospid/expression.h"

/// The part of the resolver that doesn't depend on the record types: which lines make which record.
namespace protospid::detail
{
	/// What a header or an annotation's content is matched by.
	struct head
	{
		std::span<const parser::token> tokens{};

		/// The bare word it is, or the name of the function it is.
		std::string_view name{};
		bool             is_call{ false };
	};

	/// An alternative of a variant member that a line fills.
	struct claim
	{
		const void* member{};
		std::size_t alternative{};
	};

	/// A line of a record kind, as the grouping sees it.
	struct line_info
	{
		bool annotation{};
		bool primary{};
		bool repeatable{};

		/// Matches only given words or calls, which are tried before the rest.
		bool literal{};

		bool (*matches)(const head&){};
		std::span<const claim> claims{};

		/// Adds the names the header can be written with.
		void (*names)(std::vector<std::string_view>& keywords, std::vector<std::string_view>& calls){};
	};

	struct kind_info
	{
		std::span<const line_info> lines{};
	};

	inline constexpr std::size_t no_kind = static_cast<std::size_t>(-1);

	struct raw_line
	{
		std::size_t item{};
		std::size_t kind{};
		std::size_t line{};

		/// The header this line stands for, if the written one has expansions.
		std::optional<header_choice> choice{};
	};

	struct raw_record
	{
		/// `no_kind` for the lines under an annotation that couldn't be read: they are checked and dropped.
		std::size_t kind{ no_kind };

		std::vector<raw_line> lines{};

		/// Something in it is wrong and already reported.
		bool broken{ false };

		location loc{};
	};

	struct grouped_data
	{
		std::vector<parser::item>     items{};
		std::vector<std::string_view> source_lines{};
		std::vector<raw_record>       records{};
	};

	head head_of(std::span<const parser::token> tokens);

	grouped_data group(parser::output parsed, std::span<const kind_info> kinds, std::span<const modifier_info> modifiers, file_context& context);
}
