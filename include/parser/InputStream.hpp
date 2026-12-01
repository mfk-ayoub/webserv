#ifndef PARSER_INPUTSTREAM_HPP
#define PARSER_INPUTSTREAM_HPP

#include <cstddef>

namespace parser {

/**
 * Input stream with position tracking and checkpoint/backtracking support.
 */
class InputStream {
public:
	InputStream(const char* data, size_t size);
	
	// Position management
	size_t position() const;
	bool eof() const;
	
	// Checkpoint for backtracking
	size_t pin() const;
	void reset(size_t checkpoint);
	
	// Lookahead without consuming
	char peek(size_t offset = 0) const;
	
	// Consume characters
	void consume(size_t count = 1);
	
	// Remaining data
	const char* current() const;
	size_t remaining() const;

private:
	const char* data_;
	size_t size_;
	size_t position_;
};

} // namespace parser

#endif // PARSER_INPUTSTREAM_HPP
