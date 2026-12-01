#ifndef PARSER_PARSERESULT_HPP
#define PARSER_PARSERESULT_HPP

#include <string>

namespace parser {

/**
 * Tri-state parse result: VALID, PARTIAL (need more data), or INVALID (error).
 * Template parameter T is the result type for successful parses.
 */
template <typename T>
class ParseResult {
public:
	enum State {
		VALID,    // Parse succeeded
		PARTIAL,  // Need more input data
		INVALID   // Parse error
	};

	// Static factory methods
	static ParseResult accept(const T& value);
	static ParseResult defer();
	static ParseResult reject(const char* position, const std::string& message);

	// Query methods
	bool is_valid() const;
	bool is_partial() const;
	bool is_invalid() const;

	// Accessors (only valid if state matches)
	const T& value() const;
	const char* error_position() const;
	const std::string& error_message() const;

private:
	ParseResult(State state);
	ParseResult(State state, const T& value);
	ParseResult(State state, const char* position, const std::string& message);

	State state_;
	T value_;
	const char* error_position_;
	std::string error_message_;
};

} // namespace parser

#include "parser/ParseResult.tpp"

#endif // PARSER_PARSERESULT_HPP
