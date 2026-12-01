#ifndef PARSER_LEXER_HPP
#define PARSER_LEXER_HPP

#include "parser/InputStream.hpp"
#include "parser/StringView.hpp"

namespace parser {

/**
 * Lexer utility providing compositional tokenization primitives.
 * Uses verb-based naming convention.
 */
class Lexer {
public:
	explicit Lexer(InputStream& stream);
	
	// Single character/string matching
	bool resolve_char(char c);
	bool resolve_string(const char* str);
	
	// Conditional consumption with predicate
	template <typename Predicate>
	StringView consume_while(Predicate pred);
	
	// Consume until delimiter
	StringView consume_until(char delim);
	StringView consume_until(const char* delims);
	
	// Fixed amount consumption
	StringView consume(size_t count);
	
	// Checkpoint management
	size_t pin() const;
	void reset(size_t checkpoint);
	StringView commit();
	
	// Lookahead
	char peek(size_t offset = 0) const;
	const char* peek_ptr() const;  // Get current pointer for error reporting
	bool eof() const;
	
	// Position info
	size_t position() const;
	size_t remaining() const;

private:
	InputStream& stream_;
	size_t pinned_position_;
};

} // namespace parser

#include "parser/Lexer.tpp"

#endif // PARSER_LEXER_HPP
