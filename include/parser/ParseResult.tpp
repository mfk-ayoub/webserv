#ifndef PARSER_PARSERESULT_TPP
#define PARSER_PARSERESULT_TPP

#include "parser/ParseResult.hpp"

namespace parser {

// Template implementation

template <typename T>
ParseResult<T>::ParseResult(State state)
	: state_(state), value_(), error_position_(NULL), error_message_() {}

template <typename T>
ParseResult<T>::ParseResult(State state, const T& value)
	: state_(state), value_(value), error_position_(NULL), error_message_() {}

template <typename T>
ParseResult<T>::ParseResult(State state, const char* position, const std::string& message)
	: state_(state), value_(), error_position_(position), error_message_(message) {}

template <typename T>
ParseResult<T> ParseResult<T>::accept(const T& value) {
	return ParseResult(VALID, value);
}

template <typename T>
ParseResult<T> ParseResult<T>::defer() {
	return ParseResult(PARTIAL);
}

template <typename T>
ParseResult<T> ParseResult<T>::reject(const char* position, const std::string& message) {
	return ParseResult(INVALID, position, message);
}

template <typename T>
bool ParseResult<T>::is_valid() const {
	return state_ == VALID;
}

template <typename T>
bool ParseResult<T>::is_partial() const {
	return state_ == PARTIAL;
}

template <typename T>
bool ParseResult<T>::is_invalid() const {
	return state_ == INVALID;
}

template <typename T>
const T& ParseResult<T>::value() const {
	return value_;
}

template <typename T>
const char* ParseResult<T>::error_position() const {
	return error_position_;
}

template <typename T>
const std::string& ParseResult<T>::error_message() const {
	return error_message_;
}

} // namespace parser

#endif // PARSER_PARSERESULT_TPP
