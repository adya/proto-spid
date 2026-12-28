#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	namespace
	{
		bool is_trivia(const lex& t)
		{
			return t.type_ == lex::space || t.type_ == lex::comment || t.type_ == lex::directive || (t.disabled() && t.type_ != lex::newline);
		}
	}

	std::vector<entry> significant::operator()(const lexer::output& lexed, file_context&) const
	{
		std::vector<entry> result;
		bool               spaced = false;
		bool               line_first = true;
		for (const auto& t : lexed.tokens) {
			if (t.type_ == lex::newline) {
				spaced = true;
				line_first = true;
			} else if (is_trivia(t)) {
				spaced = spaced || t.type_ == lex::space;
			} else {
				result.push_back({ &t, spaced, line_first });
				spaced = false;
				line_first = false;
			}
		}
		return result;
	}
}
