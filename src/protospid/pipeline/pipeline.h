#pragma once
#include "protospid/pipeline/context_runner.h"
#include "protospid/pipeline/context_stages.h"
#include "protospid/pipeline/main_runner.h"
#include "protospid/type_list.h"

namespace protospid
{
	namespace detail
	{
		template <class T>
		inline constexpr bool always_false = false;

		template <class R>
		concept traces = requires(R& runner, log_sink sink) { runner.trace(std::move(sink)); };

		/// The types of the values the stages of a pipeline have put in the context so far.
		/// `Forwarded` reach the scopes after the one the pipeline is in;
		/// `Local` is only available within the current scope.
		template <class Forwarded, class Local>
		struct known_values;

		template <class... F, class... L>
		struct known_values<type_list<F...>, type_list<L...>>
		{
			/// What the stages of the scope the pipeline is in can read.
			using readable = type_list<F..., L...>;

			/// What the stages of the next scope can read.
			using forwarded = known_values<type_list<F...>, type_list<>>;

			template <class... Added>
			using forwarded_with = known_values<type_list<F..., Added...>, type_list<L...>>;

			template <class... Added>
			using local_with = known_values<type_list<F...>, type_list<L..., Added...>>;

			/// Whether the scope the pipeline is in has put a value of type `T` in its context.
			template <class T>
			static constexpr bool local_has = list_has<T, type_list<L...>>::value;

			/// What the context has once the value of type `T` that the scope put there is gone.
			template <class T>
			using without_local = known_values<type_list<F...>, typename list_without<T, type_list<L...>>::type>;
		};

		template <class Values, class Added, bool Forwards>
		struct known_values_with;

		template <class Values, class... Added>
		struct known_values_with<Values, type_list<Added...>, true>
		{
			using type = typename Values::template forwarded_with<Added...>;
		};

		template <class Values, class... Added>
		struct known_values_with<Values, type_list<Added...>, false>
		{
			using type = typename Values::template local_with<Added...>;
		};

		using no_known_values = known_values<type_list<>, type_list<>>;
	}

	template <class Scope, class Runner, class Plan, class Values = detail::no_known_values>
	class pipeline_t
	{
		using following = typename Scope::following;

		using current_output = typename Plan::template at<Scope>::output;

		/// The input of the first stage of scope `Target`.
		template <scope::type Target>
		using input_to = std::conditional_t<std::same_as<Target, Scope>, current_output, typename Target::template input<Plan>>;

		/// The context given to the stages of scope `Target`. 
		template <scope::type Target>
		using context_to = std::conditional_t<std::same_as<Target, Scope>, typename Plan::template at<Scope>::context_type, typename Target::template context<Plan>>;

		/// Whether `Stage` can be called with the input and context of scope `Target`.
		template <scope::type Target, class Stage>
		static constexpr bool fits_in = std::invocable<const Stage&, input_to<Target>, context_to<Target>&>;

		/// Whether every value `Stage` needs is among `Readable`.
		template <class Stage, class Readable>
		static constexpr bool needs_met = detail::list_covers<needs_of<Stage>, Readable>::value;

		/// Whether `Stage` can join the scope the pipeline is in.
		template <class Stage>
		static constexpr bool fits_here = Scope::holds_stages && fits_in<Scope, Stage> && needs_met<Stage, typename Values::readable>;

		/// Whether `Stage` can start the next scope.
		template <class Stage>
		static constexpr bool fits_next = Runner::advances && following::reachable && fits_in<following, Stage> && needs_met<Stage, typename Values::forwarded::readable>;

		/// What the context has after `Stage`, which `Added` is the `provides` of, was put in scope `Target`.
		template <class Base, scope::type Target, class Added>
		using known_after = typename detail::known_values_with<Base, Added, Target::forwards_values>::type;

	public:
		pipeline_t(Runner runner, Plan plan) :
			runner_(std::move(runner)), plan_(std::move(plan)) {}

		/// Whether `then` takes `Stage` at this point of the pipeline.
		template <class Stage>
		static constexpr bool accepts = fits_here<Stage> || fits_next<Stage>;

		/// A stage of the scope the pipeline is in, or the first stage of the next one if the runner moves on to it.
		template <class Stage>
			requires(fits_here<Stage> || fits_next<Stage>)
		auto then(Stage stage) &&
		{
			return std::move(*this).then(std::string{ detail::type_name<Stage>() }, std::move(stage));
		}

		/// The same, with `name` as what the trace calls the stage: for a lambda, whose type has no readable name.
		template <class Stage>
			requires(fits_here<Stage> || fits_next<Stage>)
		auto then(std::string name, Stage stage) &&
		{
			if constexpr (fits_here<Stage>) {
				return std::move(*this).template moved_to<Scope, known_after<Values, Scope, provides_of<Stage>>>(std::move(plan_.template get<Scope>()).then(std::move(name), std::move(stage)));
			} else {
				return std::move(*this).template moved_to<following, known_after<typename Values::forwarded, following, provides_of<Stage>>>(detail::stages<context_to<following>, input_to<following>>{}.then(std::move(name), std::move(stage)));
			}
		}

		template <class Stage>
			requires(!accepts<Stage>)
		auto then(Stage) &&
		{
			static_assert(detail::always_false<Stage>, "the stage does not fit here: it belongs to a scope the pipeline has already left or can't enter, it does not take what the stage before it returns, or it needs a value in the context that no stage before it put there");
			return std::move(*this);
		}

		template <class Stage>
			requires(!accepts<Stage>)
		auto then(std::string, Stage stage) &&
		{
			return std::move(*this).then(std::move(stage));
		}

		/// Traces every stage to `sink`, and an empty sink turns tracing off. The last call wins, wherever in the chain it is.
		pipeline_t traced(log_sink sink) &&
			requires detail::traces<Runner>
		{
			runner_.trace(std::move(sink));
			return std::move(*this);
		}

		/// Sets the value of type `T` in the context of the scope the pipeline is in, for the stages after this point.
		template <class T>
			requires Scope::holds_stages
		auto context(T value) &&
		{
			return std::move(*this).template moved_to<Scope, known_after<Values, Scope, type_list<T>>>(std::move(plan_.template get<Scope>()).then(detail::set_value<T>{ std::move(value) }));
		}

		/// Edits the value of type `T` in the context of the scope the pipeline is in, for the stages after this point. 
		template <class T, class Edit>
			requires(Scope::holds_stages && std::invocable<const Edit&, T&>)
		auto context(Edit edit) &&
		{
			return std::move(*this).template moved_to<Scope, known_after<Values, Scope, type_list<T>>>(std::move(plan_.template get<Scope>()).then(detail::edit_value<T, Edit>{ std::move(edit) }));
		}

		/// Edits the value of type `T` in the context of the scope the pipeline is in, from what the stage before this point returned, which is passed on as it is.
		template <class T, class Edit>
			requires(Scope::holds_stages && std::invocable<const Edit&, T&, const std::remove_cvref_t<current_output>&>)
		auto context(Edit edit) &&
		{
			return std::move(*this).template moved_to<Scope, known_after<Values, Scope, type_list<T>>>(std::move(plan_.template get<Scope>()).then(detail::edit_value_from<T, Edit>{ std::move(edit) }));
		}

		/// Removes the value of type `T` from the context of the scope the pipeline is in, for the stages after this point, which can no longer name it in `needs`.
		/// It takes only a value a stage or `context` of this scope put there, not one inherited from an earlier scope.
		template <class T>
			requires(Scope::holds_stages && Values::template local_has<T>)
		auto context_erase() &&
		{
			return std::move(*this).template moved_to<Scope, typename Values::template without_local<T>>(std::move(plan_.template get<Scope>()).then(detail::erase_value<T>{}));
		}

		/// Runs the stages. The runner decides what it takes and returns; a pipeline that reads files takes an executor and returns what the last stage returned.
		template <class... Args>
			requires requires(Runner& runner, Plan& plan, Args&&... args) { runner.template run<Scope>(plan, std::forward<Args>(args)...); }
		decltype(auto) run(Args&&... args) &&
		{
			return runner_.template run<Scope>(plan_, std::forward<Args>(args)...);
		}

	private:
		Runner runner_;
		Plan   plan_;

		/// The same pipeline in scope `Target`, with that scope's stages replaced and `NewValues` as what its context has.
		template <scope::type Target, class NewValues, class Stages>
		auto moved_to(Stages stages) &&
		{
			auto next = std::move(plan_).template with<Target>(std::move(stages));
			return pipeline_t<Target, Runner, decltype(next), NewValues>{ std::move(runner_), std::move(next) };
		}
	};

	/// Starts a pipeline of stages, each given what the one before returned.
	///
	/// The pipeline moves through the scopes `list` (the items), `file` (one item), `merge` (what every item gave) and `report` (the finished report).
	/// Each scope has its own context, which the runner gives to the stages.
	/// It starts in no scope: the first stage added with `then` must be one that lists the items, such as `loader`.
	/// Later stages join the scope the pipeline is in, or the first stage of the next scope when the previous one's output fits it.
	///
	/// A stage that reads values from its context must declare them in `needs`, and one that puts values there in `provides`;
	/// `then` takes the stage only if what it needs was put in the context by a stage before it, `.context<T>(...)` included.
	/// A stage that does not fit is a compile error.
	///
	/// Interact with it by chaining:
	///   - `then(stage)` adds a stage, traced by its type name, and `then(name, stage)` one traced as `name`;
	///   - `context<T>(value)` / `context<T>(edit)` sets or edits a value in the current scope's context for the stages after it;
	///   - `context<T>(edit)` with an `edit(T&, const Output&)` fills the value from what the stage before returned;
	///   - `context_erase<T>()` removes a value the current scope put in its context;
	///   - `traced(sink)` traces every stage to `sink`;
	///   - `run(executor)` runs it, and returns what the last stage returned.
	/// Each call consumes the pipeline and returns the next one, so call them on a temporary or `std::move` it.
	///
	/// To start a nested pipeline inside a stage's own context, use `pipeline(context)` instead.
	inline auto pipeline()
	{
		return pipeline_t<scope::none, detail::main_runner, detail::no_plan>{ {}, {} };
	}

	/// Starts a nested pipeline of stages, each given what the one before returned, that runs inside `context`, a stage's own context.
	///
	/// The nested pipeline stays in the scope that `context` belongs to (`list`, `file`, `merge` or `report`) and never moves on to another one.
	/// It inherits what that scope's context has, so stages added with `then` can read it.
	/// `Context` has to be the context of one of the scopes.
	///
	/// A stage that reads values from the context must declare them in `needs`, and one that puts values there in `provides`;
	/// `then` takes the stage only if what it needs was put in the context by the scope or by a stage before it, `.context<T>(...)` included.
	/// A stage that does not fit is a compile error.
	///
	/// Interact with it by chaining:
	///   - `then(stage)` adds a stage, traced by its type name, and `then(name, stage)` one traced as `name`;
	///   - `context<T>(value)` / `context<T>(edit)` sets or edits a value in the scope's context for the stages after it;
	///   - `context<T>(edit)` with an `edit(T&, const Output&)` fills the value from what the stage before returned;
	///   - `context_erase<T>()` removes a value that a stage or `context` of this pipeline put in the scope's context, so it does not outlive the pipeline;
	///   - `traced(sink)` traces every stage to `sink`;
	///   - `run()` runs the stages in `context` directly, and returns what the runner returns.
	/// Each call consumes the pipeline and returns the next one, so call them on a temporary or `std::move` it.
	///
	/// To start the top-level pipeline that reads the files, use `pipeline()` instead.
	template <class Context>
		requires(!std::is_void_v<scope::of<Context>>)
	auto pipeline(Context& context)
	{
		using where = scope::of<Context>;

		auto stages = detail::stages<Context, no_input>{};
		auto plan = detail::no_plan{}.template with<where>(std::move(stages));
		return pipeline_t<where, detail::context_runner<Context>, decltype(plan)>{ detail::context_runner<Context>{ context }, std::move(plan) };
	}
}
