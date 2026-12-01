#include "parser/Lexer.hpp"
#include <cstring>

namespace parser {

Lexer::Lexer(InputStream& stream)
	: stream_(stream), pinned_position_(0) {}

bool Lexer::resolve_char(char c) {
	if (stream_.eof() || stream_.peek() != c) {
		return false;
	}
	stream_.consume(1);
	return true;
}

bool Lexer::resolve_string(const char* str) {
	size_t len = std::strlen(str);
	size_t checkpoint = stream_.pin();
	
	for (size_t i = 0; i < len; ++i) {
		if (stream_.eof() || stream_.peek() != str[i]) {
			stream_.reset(checkpoint);
			return false;
		}
		stream_.consume(1);
	}
	
	return true;
}

StringView Lexer::consume_until(char delim) {
	const char* start = stream_.current();
	size_t count = 0;
	
	while (!stream_.eof() && stream_.peek() != delim) {
		stream_.consume(1);
		++count;
	}
	
	return StringView(start, count);
}

StringView Lexer::consume_until(const char* delims) {
	const char* start = stream_.current();
	size_t count = 0;
	
	while (!stream_.eof()) {
		char c = stream_.peek();
		bool found = false;
		
		for (const char* d = delims; *d != '\0'; ++d) {
			if (c == *d) {
				found = true;
				break;
			}
		}
		
		if (found) {
			break;
		}
		
		stream_.consume(1);
		++count;
	}
	
	return StringView(start, count);
}

StringView Lexer::consume(size_t count) {
	const char* start = stream_.current();
	size_t actual = 0;
	
	while (actual < count && !stream_.eof()) {
		stream_.consume(1);
		++actual;
	}
	
	return StringView(start, actual);
}

size_t Lexer::pin() const {
	return stream_.pin();
}

void Lexer::reset(size_t checkpoint) {
	stream_.reset(checkpoint);
}

StringView Lexer::commit() {
	size_t current_pos = stream_.position();
	const char* start = stream_.current() - (current_pos - pinned_position_);
	size_t length = current_pos - pinned_position_;
	pinned_position_ = current_pos;
	return StringView(start, length);
}

char Lexer::peek(size_t offset) const {
	return stream_.peek(offset);
}

const char* Lexer::peek_ptr() const {
	return stream_.current();
}

bool Lexer::eof() const {
	return stream_.eof();
}

size_t Lexer::position() const {
	return stream_.position();
}

size_t Lexer::remaining() const {
	return stream_.remaining();
}

} // namespace parser
