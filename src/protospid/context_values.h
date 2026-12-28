#pragma once
#include "protospid/diagnostic.h"
#include "protospid/trace.h"

namespace protospid
{
	/// What a stage keeps in its context for the stages after it, one value for each type.
	///
	/// A context looks a value up in its own store first and then in the one it inherits, which is the store of the scope before it:
	/// the list scope's values reach the file, merge and report scopes, the merge scope's reach the report scope. Setting a value
	/// only changes the store of the context it is called on, so a file's value never reaches another file or the merge scope.
	class context_values
	{
	public:
		/// Sets the value of type `T`, replacing the one it has.
		template <class T>
		void set(T value)
		{
			own[key<T>()] = std::make_shared<T>(std::move(value));
		}

		/// Sets the value of type `T` if neither this context nor the ones it inherits from have one. `make` is not called otherwise.
		template <class T, class Make>
		void set_default(Make&& make)
		{
			if (!find<T>())
				set<T>(std::forward<Make>(make)());
		}

		/// Calls `change` with the value of type `T` that this context sees, in place. An inherited value is copied into this context first,
		/// so the stores of the other scopes don't change; without a value, `T{}` is made.
		template <class T, class Change>
		void edit(Change&& change)
		{
			auto found = own.find(key<T>());
			if (found == own.end()) {
				const T* inherited_value = inherited ? inherited->template find<T>() : nullptr;
				found = own.emplace(key<T>(), std::make_shared<T>(inherited_value ? *inherited_value : T{})).first;
			}
			std::forward<Change>(change)(*static_cast<T*>(found->second.get()));
		}

		/// Removes the value of type `T` this context holds itself.
		template <class T>
		void erase() noexcept
		{
			own.erase(key<T>());
		}

		/// The value of type `T`, or `nullptr` if there is none.
		template <class T>
		const T* find() const noexcept
		{
			if (const auto found = own.find(key<T>()); found != own.end())
				return static_cast<const T*>(found->second.get());
			return inherited ? inherited->template find<T>() : nullptr;
		}

		/// The value of type `T`. Throws a diagnostic, which fails the stage, if there is none.
		template <class T>
		const T& get() const
		{
			if (const T* value = find<T>())
				return *value;
			throw diagnostic::pipeline_stage_failed(std::format("nothing set {} in the context", detail::type_name<T>()));
		}

		/// Makes the values of `from` visible to this context. `from` has to outlive it and must not change while this one is read.
		void inherit(const context_values& from) noexcept
		{
			inherited = &from;
		}

	protected:
		context_values() = default;

	private:
		template <class T>
		static const void* key() noexcept
		{
			static char tag;
			return &tag;
		}

		std::map<const void*, std::shared_ptr<void>> own{};
		const context_values*                        inherited{ nullptr };
	};
}
