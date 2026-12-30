#include "protospid/syntax.h"

#include "protospid/utils.h"

namespace protospid::detail
{
	namespace
	{
		using token = parser::token;

		/// The word a header names: itself, or the name of the function it is.
		const token::word* name_of(const token& t)
		{
			const auto* function = t.as<token::function>();
			const auto* word = function ? function->name->as<token::word>() : t.as<token::word>();
			return word && !word->quoted ? word : nullptr;
		}

		bool has_name(std::span<const std::string_view> names, std::string_view name)
		{
			return std::ranges::any_of(names, [&](std::string_view known) { return utils::iequals(known, name); });
		}
	}

	sides split(const parser::item& declaration)
	{
		const std::span<const token> contents = declaration.contents;

		const auto assign = std::ranges::find_if(contents, [](const token& t) { return t.is_symbol(lexer::token::assign); });
		const auto header = contents.first(static_cast<std::size_t>(assign - contents.begin()));
		const auto body = contents.subspan(header.size() + 1);

		return { header, body, after(body.empty() ? *assign : body.back()) };
	}

	bool is_keyword(std::span<const parser::token> header, std::string_view name)
	{
		if (header.size() != 1)
			return false;
		const auto* word = header.front().as<token::word>();
		return word && !word->quoted && utils::iequals(word->text, name);
	}

	bool is_call(std::span<const parser::token> header, std::string_view name)
	{
		if (header.size() != 1 || !header.front().is<token::function>())
			return false;
		const auto* word = name_of(header.front());
		return word && utils::iequals(word->text, name);
	}

	std::optional<std::vector<argument>> call_arguments(std::span<const parser::token> header, std::string_view name, std::span<const modifier_info> modifiers)
	{
		if (!is_call(header, name))
			return std::nullopt;
		return read_arguments(header.front(), modifiers);
	}

	void reject_header(std::span<const parser::token> header, std::span<const std::string_view> keywords, std::span<const std::string_view> calls)
	{
		const token& first = header.front();
		const auto*  word = name_of(first);
		if (!word)
			throw diagnostic::syntax_unexpected(first.text, first.loc());

		const bool is_function = first.is<token::function>();
		const bool keyword = has_name(keywords, word->text);
		const bool call = has_name(calls, word->text);
		if (!keyword && !call)
			throw diagnostic::syntax_unknown_declaration(word->text, first.loc());

		if (is_function && !call)
			throw diagnostic::syntax_wrong_header(word->text, "takes no arguments", first.loc());
		if (!is_function && !keyword)
			throw diagnostic::syntax_wrong_header(word->text, "needs its arguments in '()' right after the name", first.loc());

		// The name is right, so what follows it is not.
		throw diagnostic::syntax_unexpected(header[1].text, header[1].loc());
	}
}
