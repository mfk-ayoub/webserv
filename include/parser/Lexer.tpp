#ifndef PARSER_LEXER_TPP
#define PARSER_LEXER_TPP

#include "parser/Lexer.hpp"

namespace parser {

// Template implementation

template <typename Predicate>
StringView Lexer::consume_while(Predicate pred) {
	const char* start = stream_.current();
	size_t count = 0;
	
	while (!stream_.eof() && pred(stream_.peek())) {
		stream_.consume(1);
		++count;
	}
	
	return StringView(start, count);
}

} // namespace parser

#endif // PARSER_LEXER_TPP
