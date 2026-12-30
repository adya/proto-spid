#pragma once

#include "protospid/context.h"
#include "protospid/diagnostic.h"
#include "protospid/parser.h"
#include "protospid/type_list.h"

#include <limits>

/// What the passes of the parser share. Only the files in `parser/` include it.
namespace protospid::parser_detail
{
	using lex = lexer::token;
	using token = parser::token;
	using item = parser::item;
	using options = parser::options;
	using word = token::word;
	using number = token::number;
	using plugin = token::plugin;
	using form_ref = token::form_ref;
	using ref = token::ref;
	using function = token::function;
	using group = token::group;
	using expansion = token::expansion;
	using expanding_name = token::expanding_name;
	using expanding_form_ref = token::expanding_form_ref;
	using symbol = token::symbol;

	inline constexpr std::size_t none = std::numeric_limits<std::size_t>::max();

	inline bool is_quoted(const lex& t)
	{
		return t.type_ == lex::word && t.quoted();
	}

	inline const char* begin_of(const lex& t)
	{
		return t.value.data() - (is_quoted(t) ? 1 : 0);
	}

	inline const char* end_of(const lex& t)
	{
		return t.value.data() + t.value.size() + (is_quoted(t) ? 1 : 0);
	}

	inline const char* end_of(const token& t)
	{
		return t.text.data() + t.text.size();
	}

	inline std::string_view span(const char* begin, const char* end)
	{
		return { begin, static_cast<std::size_t>(end - begin) };
	}

	/// A token that carries meaning: what is left of the lexer's output once whitespace, comments, directives, disabled tokens and newlines are set aside.
	struct entry
	{
		const lex* tok{};

		/// Whitespace or a line break came before it.
		bool space_before{};

		/// It is the first token on its line.
		bool line_first{};

		lex::type   type() const noexcept { return tok->type_; }
		line_number line() const noexcept { return tok->loc.line(); }
	};

	inline bool is_opener(lex::type type) noexcept
	{
		return type == lex::l_paren || type == lex::l_bracket || type == lex::l_brace;
	}

	inline bool is_closer(lex::type type) noexcept
	{
		return type == lex::r_paren || type == lex::r_bracket || type == lex::r_brace;
	}

	inline bool pairs(lex::type opener, lex::type closer) noexcept
	{
		return (opener == lex::l_paren && closer == lex::r_paren) || (opener == lex::l_bracket && closer == lex::r_bracket) || (opener == lex::l_brace && closer == lex::r_brace);
	}

	/// The entries of the file. Every index the stages pass around is one into it.
	struct entry_list
	{
		std::vector<entry> list{};
	};

	struct bracket_table
	{
		/// The partner of each bracket entry, `none` for the other entries and for the ones with no partner.
		std::vector<std::size_t> match{};
	};

	/// What the stages have found wrong before the items exist. The parser sets it before `pair_brackets` and erases it after its last stage,
	/// and the stages in between read and edit it. `check_items` hands each item the errors that fall in it, so it needs them in the order of the source.
	struct parser_errors
	{
		std::vector<diagnostic> list{};
	};

	/// An annotation, from its `[` through its `]`.
	struct located_annotation
	{
		std::size_t open{};
		std::size_t close{};
	};

	/// A declaration found by its `=`, before anything is known about its annotations.
	struct located_declaration
	{
		/// The entry its header is cut from: a line start, or the first entry after the closing brackets of the declaration before it.
		std::size_t cut{};

		/// `none` for the candidate that stands for what precedes the first declaration.
		std::size_t equal{ none };
		std::size_t last_equal{ none };

		/// The entry that starts it where it can't: after the closing bracket of the declaration before it.
		std::size_t bad_start{ none };

		std::vector<std::size_t> extra_equals{};
	};

	/// A declaration with its annotations. The trailing one at the end of the list holds the annotations after the last declaration.
	struct annotated_declaration
	{
		/// Where the header starts, after its annotations.
		std::size_t header_begin{};

		/// `none` for the trailing declaration, and for the content before the first `=`.
		std::size_t equal{ none };

		std::vector<located_annotation> annotations{};
		std::vector<std::size_t>        extra_equals{};
		std::size_t                     bad_start{ none };

		/// Whether it is the one at the end that only holds annotations.
		bool trailing{};

		/// The first entry of what is before the header: its annotations.
		[[nodiscard]] std::size_t lead() const { return annotations.empty() ? header_begin : annotations.front().open; }
	};

	struct bound_declaration : annotated_declaration
	{
		/// One past its last entry. Not set for the trailing declaration.
		std::size_t end{};
	};

	/// An item of the file, as the entries it covers.
	struct located_item
	{
		item::kind kind_{};

		/// The first and last entry of the item.
		std::size_t first{};
		std::size_t last{};
	};

	struct unchecked_item : located_item
	{
		/// Of a declaration.
		std::size_t              equal{};
		std::vector<std::size_t> extra_equals{};
		std::size_t              bad_start{ none };
	};

	struct content_item : located_item
	{
		std::vector<token> contents{};
	};

	struct checked_item : content_item
	{
		std::vector<diagnostic> errors{};
	};

	struct reported_item : content_item
	{
		bool malformed{};
	};
}

namespace protospid::parser_detail
{
	/// Keeps the tokens that mean something, each with the spacing before it.
	struct significant
	{
		std::vector<entry> operator()(const lexer::output& lexed, file_context& context) const;
	};

	/// Moves the entries into the context, where they stay until the parser is done, and passes on a view of them.
	struct keep_entries
	{
		using provides = type_list<entry_list>;

		std::span<const entry> operator()(std::vector<entry> entries, file_context& context) const;
	};

	/// Pairs the brackets of the whole file with a stack. An `=` can't be inside brackets, so what is still open when one shows up was never closed.
	struct pair_brackets
	{
		using needs = type_list<parser_errors>;
		using provides = type_list<bracket_table>;

		std::span<const entry> operator()(std::span<const entry> entries, file_context& context) const;
	};

	/// Finds the declaration each `=` belongs to: the one whose header starts at the start of the `=` line, or of the line where the group right before the `=` opened.
	/// Further `=` of the same declaration are kept with it. If the first one doesn't start the file, or there is none, the list starts with a candidate without `=`.
	struct locate_declarations
	{
		using needs = type_list<bracket_table>;

		std::vector<located_declaration> operator()(std::span<const entry> entries, file_context& context) const;
	};

	/// Finds the annotations of each declaration: the `[...]` lines before it and the ones its header starts with.
	/// A `[...]` that starts its own line before a declaration, or comes first on its line, is an annotation.
	/// The candidate without `=` is dropped if all before the first declaration belongs to that declaration. The list always ends with a trailing declaration.
	struct attach_annotations
	{
		using needs = type_list<entry_list, bracket_table>;

		std::vector<annotated_declaration> operator()(std::vector<located_declaration> located, file_context& context) const;
	};

	/// Gives each declaration its end: where the annotations of the next one begin.
	struct bound_declarations
	{
		std::vector<bound_declaration> operator()(std::vector<annotated_declaration> attached, file_context& context) const;
	};

	/// Lists the annotations and declarations of the file in source order.
	struct list_items
	{
		std::vector<unchecked_item> operator()(std::vector<bound_declaration> bounded, file_context& context) const;
	};

	/// Finds what is wrong with the shape of each item: bracket problems, a `[` that is not an annotation's own, extra `=`, a bad start, a missing `=`, nothing before the `=`.
	struct check_items
	{
		using needs = type_list<entry_list, bracket_table, parser_errors>;

		std::vector<checked_item> operator()(std::vector<unchecked_item> items, file_context& context) const;
	};

	/// Builds the typed tokens of the items that have no errors so far. What it finds wrong goes to the errors of the item.
	struct parse_items
	{
		options settings{};

		using needs = type_list<entry_list, bracket_table>;

		std::vector<checked_item> operator()(std::vector<checked_item> items, file_context& context) const;
	};

	/// Reports the errors of each item, in the order of the source. An item with errors is malformed and has no contents.
	struct report_items
	{
		std::vector<reported_item> operator()(std::vector<checked_item> items, file_context& context) const;
	};

	/// Makes the parser's output items.
	struct make_items
	{
		using needs = type_list<entry_list>;

		std::vector<item> operator()(std::vector<reported_item> items, file_context& context) const;
	};
}
