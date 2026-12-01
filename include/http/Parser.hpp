#ifndef HTTP_PARSER_HPP
#define HTTP_PARSER_HPP

#include "http/Request.hpp"
#include "http/HTTPCharClass.hpp"
#include "parser/Lexer.hpp"
#include "parser/InputStream.hpp"
#include "parser/ParseResult.hpp"

namespace http {

// HTTP/1.0 parser - pure FSM with incremental parsing
class Parser {
public:
	Parser();
	
	// Parse HTTP request incrementally
	// Returns: accept(request) on complete, defer() on incomplete, reject(pos, msg) on error
	parser::ParseResult<Request> parse(parser::InputStream& stream);
	
	// Reset parser state for connection reuse (critical for pool)
	void reset();
	
	// Buffer management for body streaming (Protected Header Zone)
	// Returns safe cursor reset point (header_bytes)
	// Connection resets input_filled_ to this value after body parse
	// This discards body bytes while preserving header StringView targets
	std::size_t consumed_bytes() const;
	
	// Access parser state (for conditional reset during body streaming)
	enum State {
		METHOD,
		PATH,
		VERSION,
		HEADER_NAME,
		HEADER_VALUE,
		BODY,
		COMPLETE
	};
	
	State state() const { return state_; }

private:
	
	HTTPCharClass char_class_;
	State state_;
	Request request_;
	
	// Header parsing state
	std::string current_header_name_;
	std::string current_header_value_;
	std::size_t content_length_;
	std::size_t body_received_;
	std::size_t header_bytes_;  // Track total header size for 16KB limit
	std::size_t body_start_offset_;  // Buffer offset where body starts (for compaction)
	
	// Parsing methods
	parser::ParseResult<Request> resolve_request_line(parser::Lexer& lexer);
	parser::ParseResult<Request> resolve_headers(parser::Lexer& lexer);
	parser::ParseResult<Request> resolve_body(parser::Lexer& lexer);
	
	// Helper methods
	Method parse_method(const parser::StringView& method_str);
	bool is_valid_version(const parser::StringView& version_str);
	void normalize_header_name(std::string& name);
	bool parse_content_length(const std::string& value, std::size_t& out);
};

} // namespace http

#endif // HTTP_PARSER_HPP
