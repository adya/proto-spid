#include "protospid/preprocessor.h"

#include "protospid/builtins.h"
#include "protospid/context.h"
#include "protospid/utils.h"

namespace protospid
{
	namespace
	{
		using token = lexer::token;
		using location = lexer::location;
		using status = preprocessor::status;
		using handler = preprocessor::handler;
		using functions = std::map<std::string, handler, std::less<>>;

		struct state
		{
			const functions& handlers;
			file_context&    context;
		};
	}
}

namespace protospid
{
	namespace
	{
		struct cursor
		{
			std::span<token> tokens;
			std::size_t      pos{ 0 };

			bool is_at_end(std::size_t offset = 0) const noexcept { return (pos + offset) >= tokens.size(); }

			token& peek(std::size_t offset = 0) noexcept
			{
				const std::size_t idx = pos + offset;
				assert(idx < tokens.size());
				return tokens[idx];
			}

			token& advance() noexcept
			{
				assert(pos < tokens.size());
				return tokens[pos++];
			}

			/// Index of the newline terminating the line that begins at `pos` (or tokens.size() when the line runs to the end of input).
			std::size_t line_end() const noexcept
			{
				std::size_t end = pos;
				while (end < tokens.size() && tokens[end] != token::newline)
					++end;
				return end;
			}

			/// Advances over the rest of the current line, stopping on its terminating newline
			void consume_to_line_end() noexcept
			{
				while (!is_at_end() && peek() != token::newline)
					advance();
			}
		};
	}
}

namespace protospid
{
	namespace
	{
		/// One open #if...#endif scope.
		struct frame
		{
			/// the '#' of the opening #if, for diagnostics
			const token* if_token{ nullptr };  

			/// Flag indicating whether the currently selected branch is emitting (e.g. true).
			bool active{ false };
			
			/// Has any branch in this chain been taken yet.
			bool has_emitting_branch{ false };
			bool seen_else{ false };
		};

		/// A stack that tracks nested #if...#endif scopes and their emitting state.
		///
		/// Each frame corresponds to an open #if, and the top frame corresponds to the innermost open scope.
		/// When the stack is empty, we're in the global scope (which is emitting).
		struct frame_stack
		{
			/// Checkes whether the top of the stack is emitting.
			/// Note that for #else/#elseif/#endif directive, the top of the stack will be their initial #if, so one would need to look at the second frame.
			bool emitting() { return stack.empty() || top().active; }

			/// Checks whether the frame next to the top one is emitting.
			/// Note that for #if directive, the top of the stack points to the parent scope already, so one would need to look at the top instead.
			bool emitting_parent() { return stack.size() >= 2 ? stack[stack.size() - 2].active : true; }

			frame& top()
			{
				assert(!stack.empty());
				return stack.back();
			}

			void pop()
			{
				assert(!stack.empty());
				stack.pop_back();
			}

			void push(frame f)
			{
				stack.push_back(std::move(f));
			}

			template <typename... Args>
			void emplace(Args&&... args)
			{
				stack.emplace_back(std::forward<Args>(args)...);
			}

			bool empty() const noexcept { return stack.empty(); }

		private:
			std::vector<frame> stack{};
		};
	}
}

namespace protospid
{
	namespace
	{
		/// Recursive-descent evaluator for a single directive's condition.
		///
		/// Evaluation short-circuits.
		/// Once a branch's value is settled, operands that can no longer change it are still parsed to ensure correct syntax and argument validity.
		/// Malformed input always throws.
		struct evaluator
		{
			cursor& cur;
			state&  st;

			/// The opening directive token.
			const token& anchor;

			/// Last meaningful token seen while parsing.
			const token* last_seen{ nullptr };

			/// A position just past `tok`, for errors about something that is missing after it.
			static token after(const token& tok)
			{
				const auto length = static_cast<source_offset>(tok.value.size());
				return { token::unknown, {}, token::flags::none, location(tok.loc.pos() + length, tok.loc.line(), static_cast<column_number>(tok.loc.col() + length)) };
			}

			status run()
			{
				skip_trivia();  // settle on the first meaningful token (or the line boundary)

				if (!peek())  // only trivia before the line boundary - no condition at all
					throw diagnostic::preprocessor_expected_condition(anchor);

				const status value = parse_or();

				if (const token* extra = peek()) {  // a token remains before the line's end
					if (*extra == token::r_paren)
						throw diagnostic::preprocessor_unbalanced_paren(*extra);
					throw diagnostic::preprocessor_expected_condition(*extra);
				}
				return value;
			}

		private:
			token* peek() const
			{
				return (cur.is_at_end() || cur.peek() == token::newline) ? nullptr : &cur.peek();
			}

			/// Advances to the next meaningful (non-trivia) token and returns the current one.
			token* advance()
			{
				token* t = peek();
				assert(t);
				last_seen = t;
				cur.advance();
				skip_trivia();
				return t;
			}
			bool is_at(token::type type) const
			{
				const token* t = peek();
				return t && *t == type;
			}

			/// Consumes spaces and comments so the cursor points to the next meaningful token.
			void skip_trivia()
			{
				while (!cur.is_at_end() && (cur.peek() == token::space || cur.peek() == token::comment))
					cur.advance();
			}

			bool is_function(std::string_view name) const
			{
				return st.handlers.contains(name);
			}

			// The function names for the error about an unknown one, e.g. "'active' or 'exists'". The built-in ones come first.
			std::string function_names() const
			{
				std::vector<std::string> names;
				for (const auto first : { "active"sv, "exists"sv }) {
					if (st.handlers.contains(first))
						names.push_back(std::format("'{}'", first));
				}
				for (const auto& [name, fn] : st.handlers) {
					if (name != "active"sv && name != "exists"sv)
						names.push_back(std::format("'{}'", name));
				}
				return utils::one_of(names);
			}

			// The overloaded status operators (|| / && / !) don't short-circuit, so every operand is
			// parsed and evaluated. That's intentional: each function call validates its argument and
			// emits its own warnings (per appearance), and `unknown` is absorbed by a settled operand
			// anyway, so the result is the same as a short-circuiting evaluator would produce.
			status parse_or()
			{
				status value = parse_and();
				while (is_at(token::comma)) {
					advance();
					value = value || parse_and();
				}
				return value;
			}

			status parse_and()
			{
				status value = parse_not();
				while (is_at(token::plus)) {
					advance();
					value = value && parse_not();
				}
				return value;
			}

			status parse_not()
			{
				if (is_at(token::hyphen)) {
					advance();
					return !parse_not();
				}
				return parse_primary();
			}

			status parse_primary()
			{
				const token* t = peek();
				if (!t)  // ran out mid-expression (e.g. a trailing operator "B, A+" )
					throw diagnostic::preprocessor_expected_condition(last_seen ? *last_seen : anchor);

				if (*t == token::l_paren) {
					advance();
					const status value = parse_or();
					if (!is_at(token::r_paren))
						throw diagnostic::preprocessor_unbalanced_paren(*t);
					advance();
					return value;
				}

				if (*t == token::word) {
					if (is_function(t->value))
						return parse_function();
					throw diagnostic::preprocessor_unknown_function(function_names(), *t);
				}

				if (*t == token::r_paren)
					throw diagnostic::preprocessor_unbalanced_paren(*t);

				throw diagnostic::preprocessor_expected_condition(*t);
			}

			status parse_function()
			{
				const token* func = advance();

				if (!is_at(token::l_paren))
					throw diagnostic::preprocessor_expected_argument(func->value, after(*func));
				advance();  // consume '('

				std::string      materialized;
				std::string_view arg;
				const token*     arg_token = nullptr;
				if (const token* head = peek(); head && *head == token::word && head->quoted()) {
					arg_token = advance();
					materialized = arg_token->unescaped_value();
					arg = materialized;
				} else {
					const token* first = nullptr;
					const token* last = nullptr;
					while (peek() && !is_at(token::r_paren)) {
						const token* t = advance();
						if (!first)
							first = t;
						last = t;
					}
					if (!first)  // empty argument list: the ')' where the argument belongs, or the line's end
						throw diagnostic::preprocessor_expected_argument(func->value, peek() ? *peek() : after(*last_seen));
					arg_token = first;
					arg = join(first, last);
				}

				if (!is_at(token::r_paren)) {
					const token* unexpected = peek();
					throw diagnostic::preprocessor_unclosed_function(func->value, unexpected ? *unexpected : after(*last_seen));
				}
				advance();  // consume ')'

				return call(*func, arg, *arg_token);
			}

			// Runs the function, which owns the determination (validation, resolution, activeness) and reports
			// through its context. An exception from the function becomes an error at the argument.
			status call(const token& func, std::string_view arg, const token& arg_token)
			{
				function_context context{ st.context, func, arg_token };

				std::optional<status> result;
				try {
					result = st.handlers.find(func.value)->second(context, arg);
				} catch (const diagnostic&) {
					absorb(context);
					throw;
				} catch (const std::exception& e) {
					absorb(context);
					throw diagnostic::preprocessor_function_error(func.value, e.what(), arg_token);
				}

				absorb(context);
				return *result;
			}

			// Takes what the function reported. The first error fails the directive; what came before it is kept.
			void absorb(const function_context& context)
			{
				for (const auto& line : context.notes())
					st.context.note(line);
				for (const auto& reported : context.reported()) {
					if (reported.severity_ == diagnostic::severity::error)
						throw reported;
					st.context.report(reported);
				}
			}

			/// Reconstructs the original source slice spanning [first, last], including any interior whitespace.
			static std::string_view join(const token* first, const token* last)
			{
				const char* begin = first->value.data();
				const char* end = last->value.data() + last->value.size();
				return { begin, static_cast<std::size_t>(end - begin) };
			}
		};

		status evaluate(cursor& cur, state& st, const token& anchor)
		{
			return evaluator{ cur, st, anchor }.run();
		}
	}
}

namespace protospid
{
	namespace
	{
		void parse_if(cursor& cur, frame_stack& stack, state& st, const token& if_token)
		{
			// An emitting scope evaluates the condition (the evaluator walks it through the cursor). A
			// dead scope must not evaluate - and so must not validate - its condition, so it skips over
			// the unevaluated condition instead. Either way the cursor ends on the line's newline.
			bool taken = false;
			if (stack.emitting())
				taken = evaluate(cur, st, if_token) != status::inactive;
			else
				cur.consume_to_line_end();
			stack.emplace(&if_token, taken, taken, false);
		}

		void parse_elseif(cursor& cur, frame_stack& stack, state& st, const token& keyword)
		{
			if (stack.empty() || stack.top().seen_else)
				throw diagnostic::preprocessor_unexpected_else(keyword);

			frame& f = stack.top();
			if (!f.has_emitting_branch && stack.emitting_parent()) {
				// This branch is eligible, so evaluate its condition (the evaluator walks it through the cursor).
				if (evaluate(cur, st, keyword) != status::inactive) {
					f.active = true;
					f.has_emitting_branch = true;
				} else {
					f.active = false;
				}
			} else {
				// Not eligible (dead parent, or a branch was already taken): skip the unevaluated condition.
				cur.consume_to_line_end();
				f.active = false;
			}
		}

		// #else and #endif take nothing but a comment on their line. Anything else is ignored with a warning.
		void expect_line_end(cursor& cur, const token& keyword, file_context& context)
		{
			while (!cur.is_at_end() && (cur.peek() == token::space || cur.peek() == token::comment))
				cur.advance();
			if (!cur.is_at_end() && cur.peek() != token::newline) {
				context.report(diagnostic::preprocessor_trailing_text(keyword.value, cur.peek()));
				cur.consume_to_line_end();
			}
		}

		void parse_else(cursor& cur, frame_stack& stack, file_context& context, const token& keyword)
		{
			if (stack.empty() || stack.top().seen_else)
				throw diagnostic::preprocessor_unexpected_else(keyword);

			frame& f = stack.top();
			f.active = stack.emitting_parent() && !f.has_emitting_branch;
			f.has_emitting_branch = true;
			f.seen_else = true;
			expect_line_end(cur, keyword, context);
		}

		void parse_endif(cursor& cur, frame_stack& stack, file_context& context, const token& keyword)
		{
			if (stack.empty())
				throw diagnostic::preprocessor_unexpected_endif(keyword);
			stack.pop();
			expect_line_end(cur, keyword, context);
		}

		void parse_directive(cursor& cur, frame_stack& stack, state& st)
		{
			assert(cur.peek() == token::directive);

			const std::size_t start = cur.pos;
			const std::size_t line_end = cur.line_end();

			token&                 directive = cur.advance();
			const std::string_view name = directive.value.substr(1);  // strip the leading '#'

			// Directives are the preprocessor's own: the whole line is consumed here and never reaches later stages.
			for (std::size_t i = start; i < line_end; ++i)
				cur.tokens[i].set_disabled();

			if (name == "if"sv)
				parse_if(cur, stack, st, directive);
			else if (name == "elseif"sv)
				parse_elseif(cur, stack, st, directive);
			else if (name == "else"sv)
				parse_else(cur, stack, st.context, directive);
			else if (name == "endif"sv)
				parse_endif(cur, stack, st.context, directive);
			else
				throw diagnostic::preprocessor_unknown_directive(directive);

			// Every handler leaves the cursor on the line's terminating newline:
			// an evaluated #if/#elseif consumes its condition through the cursor, 
			// and the cases without a traversed condition (#else/#endif, or an unevaluated #if/#elseif branch) reach the line end themselves.
			assert(cur.is_at_end() || cur.peek() == token::newline);
		}
	}
}

namespace protospid
{
	preprocessor::preprocessor()
	{
		with_handler("active", &builtin::active);
		with_handler("exists", &builtin::exists);
	}

	lexer::output preprocessor::operator()(lexer::output lexed, file_context& context) const
	{
		cursor      cur{ lexed.tokens, 0 };
		frame_stack stack{};
		state       st{ handlers, context };

		while (!cur.is_at_end()) {
			if (cur.peek() == token::directive) {
				parse_directive(cur, stack, st);
				continue;
			}

			if (!stack.emitting())
				cur.peek().set_disabled();

			cur.advance();
		}

		if (!stack.empty())
			throw diagnostic::preprocessor_unterminated_if(*stack.top().if_token);

		return lexed;
	}
}
