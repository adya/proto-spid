#pragma once
#include "protospid/diagnostic.h"
#include "protospid/modifiers.h"
#include "protospid/parser.h"

namespace protospid
{
	/// Where an expansion stood in a condition: 0 is filled by the outermost `each` around the condition, 1 by the next.
	struct slot
	{
		std::size_t index{};
	};

	/// A word, number, FormID, plugin name, reference or `slot`, with the mod's modifiers on it. It owns its text.
	struct term
	{
		using value_type = std::variant<parser::token::word, parser::token::number, parser::token::plugin, parser::token::form_ref, parser::token::ref, slot>;

		value_type  value{};
		std::string text{};

		marks marked{};

		location loc{};

		template <class T>
		const T* as() const noexcept
		{
			return std::get_if<T>(&value);
		}
	};

	/// One argument of a call: a term, or two joined by `:`.
	using argument = std::vector<term>;

	/// What a function gives, which decides how a call of it can be used.
	enum class result : std::uint8_t
	{
		/// A condition on its own.
		yes_no,
		/// A value to compare or to use in math.
		number,
		/// A list of numbers: only a side of `==`, which asks whether the list contains the other side.
		list
	};

	/// Whether a plain term is a condition.
	enum class terms : std::uint8_t
	{
		forbidden,
		allowed
	};

	enum class expression_op : std::uint8_t
	{
		leaf,
		/// `,`
		any,
		/// `&`
		all,
		/// `-` before a condition.
		negate,
		add,
		subtract,
		multiply,
		divide,
		equals,
		less,
		greater,
		less_equal,
		greater_equal,
		/// Repeats a condition. Children: the choices, made of `any`, `all` and `negate`, then the condition they fill.
		each
	};

	/// A node of an expression: a leaf with a value, or an operator with its operands.
	template <class Leaf>
	struct expression_tree
	{
		using op = expression_op;

		op                           kind{ op::leaf };
		std::vector<expression_tree> children{};
		std::optional<Leaf>          value{};
		location                     loc{};

		template <class T>
		const T* as() const noexcept
		{
			return value ? std::get_if<T>(&*value) : nullptr;
		}
	};

	/// A call of one of a mod's functions.
	struct call_node
	{
		/// Which of the functions the expression was read with.
		std::size_t function{};
		result      result_{};

		std::vector<argument> arguments{};
		location              loc{};
		marks                 marked{};
	};

	using syntax_tree = expression_tree<std::variant<double, term, call_node>>;

	/// A function as the expression reader knows it.
	struct function_info
	{
		std::string_view name{};
		result           result_{};
		std::size_t      parameters{};
		bool             takes_marks{};
	};

	namespace detail
	{
		/// One of the headers a header with expansions stands for.
		struct header_choice
		{
			/// The word, or the function of that name with no tokens in it.
			parser::token name{};

			/// Of a call.
			std::optional<std::vector<argument>> arguments{};
		};

		/// The headers `header` stands for, or nothing if it has no expansions.
		std::optional<std::vector<header_choice>> expand_header(std::span<const parser::token> header, std::span<const modifier_info> modifiers);

		/// Just past `t`.
		location after(const parser::token& t);

		/// Reads `tokens` as an expression, and throws what is wrong with it. `end` is where something missing at the end is reported.
		syntax_tree read_expression(std::span<const parser::token> tokens, location end, std::span<const function_info> functions, std::span<const modifier_info> modifiers, terms plain_terms, std::vector<diagnostic>& warnings);

		/// Reads `tokens` as a single term.
		term read_value(std::span<const parser::token> tokens, location end, std::span<const modifier_info> modifiers);

		/// Reads `tokens` as terms separated by `,`, writing the expansions out.
		std::vector<term> read_list(std::span<const parser::token> tokens, location end, std::span<const modifier_info> modifiers);

		/// Reads the arguments of a function token.
		std::vector<argument> read_arguments(const parser::token& function, std::span<const modifier_info> modifiers);
	}
}
