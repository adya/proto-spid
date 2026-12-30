#include "protospid/lexer.h"

namespace protospid
{
	namespace
	{
		using token = lexer::token;
		using output = lexer::output;
		using options = lexer::options;
		using location = lexer::location;
		using enum lexer::options;

		struct cursor
		{
			std::string_view source;
			source_offset    pos{ 0 };

			source_offset line_start_pos{ 0 };
			line_number   line{ 1 };
			column_number col{ 1 };

			char peek(std::size_t offset = 0) const noexcept
			{
				const std::size_t idx = pos + offset;
				return idx < source.size() ? source[idx] : '\0';
			}

			char advance() noexcept
			{
				assert(pos < source.size());
				char c = source[pos++];
				if (c == '\n') {
					line++;
					line_start_pos = pos;
					col = 1;
				} else {
					col++;
				}
				return c;
			}

			std::string_view source_line() const noexcept { return source.substr(line_start_pos, pos - line_start_pos); }

			/// Checks whether the cursor is currently pointing at the first non-whitespace character of the line.
			bool is_at_line_start(std::size_t offset = 0) const noexcept
			{
				for (std::size_t i = line_start_pos; i < pos + offset && i < source.size(); ++i)
					if (source[i] != ' ' && source[i] != '\t')
						return false;
				return true;
			}
			bool is_at_end(std::size_t offset = 0) const noexcept { return peek(offset) == '\0'; }
			bool is_at_digit(std::size_t offset = 0) const noexcept { return peek(offset) >= '0' && peek(offset) <= '9'; }
			bool is_at_hex(std::size_t offset = 0) const noexcept { return is_at_digit(offset) || (peek(offset) >= 'a' && peek(offset) <= 'f') || (peek(offset) >= 'A' && peek(offset) <= 'F'); }
			bool is_at_alpha(std::size_t offset = 0) const noexcept { return (peek(offset) >= 'a' && peek(offset) <= 'z') || (peek(offset) >= 'A' && peek(offset) <= 'Z'); }
			bool is_at_alnum(std::size_t offset = 0) const noexcept { return is_at_digit(offset) || is_at_alpha(offset); }
			bool is_at_printable(std::size_t offset = 0) const noexcept { return peek(offset) >= ' ' && peek(offset) <= '~'; }
			bool is_at_whitespace(std::size_t offset = 0) const noexcept { return peek(offset) == ' ' || peek(offset) == '\t'; }
			bool is_at_newline(std::size_t offset = 0) const noexcept { return peek(offset) == '\n'; }
			// A byte of a UTF-8 sequence, or of any other non-ASCII character.
			bool is_at_non_ascii(std::size_t offset = 0) const noexcept { return static_cast<unsigned char>(peek(offset)) >= 0x80; }
			bool is_at_token_char(std::size_t offset = 0) const noexcept { return is_at_alnum(offset) || peek(offset) == '_' || is_at_non_ascii(offset); }
			bool is_at_quote(std::size_t offset = 0) const noexcept { return peek(offset) == '"' || peek(offset) == '\''; }
		};

		struct token_builder
		{
			token::type  type_{ token::unknown };
			token::flags flags_{ token::flags::none };

			source_offset start_pos{ 0 };
			column_number start_col{ 1 };

			token_builder(std::vector<token>& tokens, cursor& cur) :
				tokens(tokens), cur(cur) {}

			/// Returns true when the builder is currently building token of given type.
			bool builds(token::type type) { return type_ == type; }

			/// Starts a new accumulating token at the current position.
			/// Call this when you recognize the beginning of a new token type.
			void start(token::type type)
			{
				assert(type_ == token::unknown);  // Can't start a new token while accumulating another one.
				type_ = type;
				flags_ = token::flags::none;
				start_pos = cur.pos;
				start_col = cur.col;
			}

			/// Finalizes currently accumulating token and resets the state for the next one.
			/// Call this before starting a new token or when you encounter a token boundary.
			void build()
			{
				if (type_ != token::unknown) {
					assert(start_pos + (cur.pos - start_pos) <= cur.source.size());
					tokens.emplace_back(type_, cur.source.substr(start_pos, cur.pos - start_pos), flags_, location{ start_pos, cur.line, start_col });
					reset();
				}
			}

			/// Creates a token at the current position.
			/// Call this for tokens of a fixed length.
			void build_in_place(token::type type, std::size_t length = 1)
			{
				build();  // build any pending token.
				tokens.emplace_back(type, cur.source.substr(cur.pos, length), token::flags::none, location{ cur.pos, cur.line, cur.col });
				reset();
				while (length-- > 0) cur.advance();
			}

			/// Creates `with_equal` if the character at the current position is followed by `=`, and `alone` otherwise.
			void build_operator(token::type alone, token::type with_equal)
			{
				if (cur.peek(1) == '=')
					build_in_place(with_equal, 2);
				else
					build_in_place(alone);
			}

			/// Emits a single Comment token spanning the current position (the comment marker) through the end of the line.
			void build_comment()
			{
				build();

				start(token::comment);

				while (!cur.is_at_end() && !cur.is_at_newline()) cur.advance();

				build();
			}

			/// Emits a single Directive token spanning the leading '#' and the keyword Word that follows it (e.g. "#if", "#elseif", "#wat").
			/// Call with the cursor on the
			/// '#'; validating the keyword is the preprocessor's job, so an unknown one is still
			/// captured here. The caller guarantees the next character begins a Word.
			void build_directive()
			{
				build();

				start(token::directive);
				cur.advance();  // consume '#'

				while (!cur.is_at_end() && cur.is_at_alpha()) cur.advance();  // consume the keyword

				build();
			}

			/// Scans a quoted Word starting at the current position (on the opening quote).
			///
			/// The word ends at the first *unescaped* occurrence of the opening delimiter. A
			/// backslash escapes the following character, so `\<delimiter>` stays inside the word
			/// and `\\` is a literal backslash that can't shield a following quote. The value is
			/// captured verbatim (escape backslashes included) to keep tokens as zero-copy views;
			/// call token::unescaped_value() to resolve them.
			///
			/// If no closing quote is found before EOL/EOF, the cursor is rolled back
			/// to the opening-quote position, a single-character Quote token is emitted, and
			/// tokenizing continues normally with the next character.
			void build_quoted_word(char quote)
			{
				build();

				const source_offset open_pos = cur.pos;
				const column_number open_col = cur.col;

				// Scan ahead for the closing quote without committing state, so we can roll back on failure.
				std::uint32_t scan_offset = 1;  // start at 1 to skip the opening quote
				bool          terminated = false;
				bool          special_chars = false;
				bool          escaped = false;
				while (!cur.is_at_end(scan_offset) && !cur.is_at_newline(scan_offset)) {
					if (!special_chars && !cur.is_at_printable(scan_offset))
						special_chars = true;

					const char c = cur.peek(scan_offset);
					if (escaped) {
						escaped = false;  // consumed by the preceding backslash
					} else if (c == '\\') {
						escaped = true;
					} else if (c == quote) {
						terminated = true;
						break;
					}

					++scan_offset;
				}

				if (!terminated) {
					// Rollback: emit a single Quote token for the opening character and resume.
					tokens.emplace_back(token::quote, cur.source.substr(open_pos, 1), token::flags::none, location{ open_pos, cur.line, open_col });
					cur.advance();  // step over the quote character
					reset();
					return;
				}

				cur.advance();  // consume opening quote

				start(token::word);

				flags_ |= token::flags::quoted;

				if (special_chars) {
					flags_ |= token::flags::special_chars;
				}

				cur.pos += scan_offset - 1;
				cur.col += scan_offset - 1;

				build();
				cur.advance();  // consume closing quote
			}

			void reset()
			{
				type_ = token::unknown;
				flags_ = token::flags::none;
				start_pos = cur.pos;
				start_col = 1;
			}

			bool is(token::flags f) const noexcept { return (static_cast<uint8_t>(flags_) & static_cast<uint8_t>(f)) != 0; }

			operator token::type() const noexcept { return type_; }

			/// number token is a decimal literal.
			bool decimal() const noexcept
			{
				assert(type_ == token::number);
				return is(token::flags::decimal);
			}

			/// number token is a hex literal.
			bool hex() const noexcept
			{
				assert(type_ == token::number);
				return is(token::flags::hex);
			}

			/// number token is a plain integer literal.
			bool integer() const noexcept
			{
				assert(type_ == token::number);
				return !decimal() && !hex();
			}

			/// word token is a quoted string captured as-is.
			bool quoted() const noexcept
			{
				assert(type_ == token::word);
				return is(token::flags::quoted);
			}

		private:
			std::vector<token>& tokens;
			cursor&             cur;
		};

		inline std::size_t estimate_token_count(std::string_view source) { return 1 + source.size() / 4; }
		inline std::size_t estimate_line_count(std::string_view source) { return 1 + source.size() / 40; }

		output scan(cursor& cur, options options)
		{
			output result{};
			result.tokens.reserve(estimate_token_count(cur.source));
			result.lines.reserve(estimate_line_count(cur.source));

			token_builder token{ result.tokens, cur };

			while (!cur.is_at_end()) {
				switch (cur.peek()) {
				// New lines
				case '\n':
					result.lines.push_back(cur.source_line());
					token.build_in_place(token::newline);

					break;
				case '\r':
					if (cur.is_at_newline(1)) {
						token.build();
						cur.advance();  // consume '\r'
					} else {
						token.build_in_place(token::unknown);
					}
					break;

				// Quotes - position aware.
				// At a fresh token boundary, a quote either opens a quoted word token (recognize_quoted_words) or emits a single quote token.
				case '"':
				case '\'':
					if (token.builds(token::unknown) && has(options, recognize_quoted_words)) {
						token.build_quoted_word(cur.peek());
					} else {
						token.build_in_place(token::quote);
					}
					break;

				// Escape - `\'` or `\"` lets a word start with a literal quote.
				case '\\':
					if (token.builds(token::unknown) && cur.is_at_quote(1)) {
						cur.advance();  // consume the backslash
						token.start(token::word);
						cur.advance();  // include the quote in the Word
					} else {
						token.build_in_place(token::backslash);
					}
					break;

				// Comments - ';' or a non-directive '#' run to the end of the line.
				case ';':
					token.build_comment();
					break;
				// When a '#' appears as the first meaningful character and is immediately followed by a word, it is recognized as a preprocessor directive.
				case '#':
					if (has(options, recognize_directives) && cur.is_at_line_start() && cur.is_at_alpha(1))
						token.build_directive();
					else
						token.build_comment();
					break;

				// Spaces
				case ' ':
				case '\t':
					token.build_in_place(token::space);
					// Skip consecutive spaces as well as any non-printable characters as they are not affecting any meaningful tokens.
					while (!cur.is_at_end() && !cur.is_at_newline() && (cur.is_at_whitespace() || (!cur.is_at_printable() && !cur.is_at_non_ascii()))) cur.advance();
					break;

				// Single-character tokens
				case '|':
					token.build_in_place(token::pipe);
					break;
				case ',':
					token.build_in_place(token::comma);
					break;
				case '~':
					token.build_in_place(token::tilde);
					break;
				case '-':
					token.build_in_place(token::hyphen);
					break;
				case '+':
					token.build_in_place(token::plus);
					break;
				case '=':
					token.build_operator(token::assign, token::equals);
					break;
				case '*':
					token.build_in_place(token::asterisk);
					break;
				case '%':
					token.build_in_place(token::percent);
					break;
				case '!':
					token.build_in_place(token::exclamation);
					break;
				case '(':
					token.build_in_place(token::l_paren);
					break;
				case ')':
					token.build_in_place(token::r_paren);
					break;
				case '[':
					token.build_in_place(token::l_bracket);
					break;
				case ']':
					token.build_in_place(token::r_bracket);
					break;
				case '{':
					token.build_in_place(token::l_brace);
					break;
				case '}':
					token.build_in_place(token::r_brace);
					break;
				case '/':
					token.build_in_place(token::slash);
					break;
				case '$':
					token.build_in_place(token::dollar);
					break;
				case '@':
					token.build_in_place(token::is_at);
					break;
				case '<':
					token.build_operator(token::less, token::less_equal);
					break;
				case '>':
					token.build_operator(token::greater, token::greater_equal);
					break;
				case '&':
					token.build_in_place(token::and_);
					break;
				case ':':
					token.build_in_place(token::colon);
					break;
				case '.':
					switch (token) {
					case token::number:
						// 123.4
						// only allow if the number hasn't been classified yet, e.g. 0x12.3 or 12.3.4 are not valid decimals.
						if (token.integer() && cur.is_at_digit(1)) {
							token.flags_ |= token::flags::decimal;
							cur.advance();
						} else {
							token.build_in_place(token::dot);
						}
						break;
					case token::unknown:
						// .1 is equivalent to 0.1, unless the dot follows another dot.
						if (cur.is_at_digit(1) && !(cur.pos > 0 && cur.source[cur.pos - 1] == '.')) {
							token.start(token::number);
							token.flags_ |= token::flags::decimal;
							cur.advance();
						} else {
							token.build_in_place(token::dot);
						}
						break;
					default:
						token.build_in_place(token::dot);
						break;
					}
					break;

				// Literals
				default:
					{
						const bool non_ascii = cur.is_at_non_ascii();
						if (!non_ascii && !cur.is_at_printable()) {  // detect special chars and mark the accumulating token
							cur.advance();
							switch (token) {
							case token::unknown:
								break;
							default:
								token.flags_ |= token::flags::special_chars;
								break;
							}
							break;
						} else if (!cur.is_at_token_char()) {  // a few unused characters in a printable range, like ^ or ?.
							token.build_in_place(token::unknown);
							break;
						}

						switch (token) {
						case token::unknown:
							if (cur.peek() == '0' && (cur.peek(1) == 'x' || cur.peek(1) == 'X') && cur.is_at_hex(2)) {
								token.start(token::number);
								token.flags_ |= token::flags::hex;
								cur.advance();
								cur.advance();  // skip "0x"
							} else if (cur.is_at_digit()) {
								token.start(token::number);
								cur.advance();
							} else {
								token.start(token::word);
								cur.advance();
							}

							break;
						case token::number:
							if (token.hex()) {
								if (cur.is_at_hex()) {
									cur.advance();
								} else {
									token.build();
									token.start(token::word);
									cur.advance();
								}
								break;
							} else if (cur.is_at_digit()) {
								cur.advance();
							} else if (token.integer()) {  // 12AB: a plain integer followed by word characters is one word
								token.type_ = token::word;
								cur.advance();
							} else {
								token.build();
								token.start(token::word);
								cur.advance();
							}
							break;
						default:
							assert(token == token::word);  // should only be reached by word, but in case lexicon will be expanded.
							cur.advance();
							break;
						}
						if (non_ascii)
							token.flags_ |= token::flags::special_chars;
						break;
					}
				}
			}

			token.build();  // emit any token still accumulating when input ends

			// Final line has no terminating '\n' to trigger the line-push in the loop above.
			// Without this, single-line input (or any input missing a trailing newline) would leave `result.lines` short by one.
			if (cur.line_start_pos < cur.source.size())
				result.lines.push_back(cur.source_line());

			return result;
		}
	}

	lexer::output lexer::tokenize(std::string_view source, lexer::options options)
	{
		// Skip UTF-8 BOM, it would otherwise stand before a directive on the first line.
		if (source.starts_with("\xEF\xBB\xBF"))
			source.remove_prefix(3);

		cursor cursor{ source, 0 };
		return scan(cursor, options);
	}

	lexer::output lexer::operator()(std::string_view text, file_context&) const
	{
		return tokenize(text);
	}
}
