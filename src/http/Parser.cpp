#include "http/Parser.hpp"
#include <cctype>
#include <cstdlib>

namespace http {

static const std::size_t MAX_HEADER_SIZE = 16384;  // 16KB limit

// Helper functors for Lexer::consume_while
struct is_alpha_pred {
	bool operator()(char c) const {
		return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
	}
};

struct is_token_pred {
	const HTTPCharClass& cc;
	explicit is_token_pred(const HTTPCharClass& char_class) : cc(char_class) {}
	bool operator()(char c) const { return cc.is_http_token(c); }
};

struct is_uri_pred {
	const HTTPCharClass& cc;
	explicit is_uri_pred(const HTTPCharClass& char_class) : cc(char_class) {}
	bool operator()(char c) const { return cc.is_uri_char(c); }
};

struct is_space_pred {
	const HTTPCharClass& cc;
	explicit is_space_pred(const HTTPCharClass& char_class) : cc(char_class) {}
	bool operator()(char c) const { return cc.is_space(c); }
};

Parser::Parser() 
	: char_class_()
	, state_(METHOD)
	, request_()
	, current_header_name_()
	, current_header_value_()
	, content_length_(0)
	, body_received_(0)
	, header_bytes_(0)
	, body_start_offset_(0) {}

void Parser::reset() {
	state_ = METHOD;
	request_ = Request();  // Clear request data
	current_header_name_.clear();
	current_header_value_.clear();
	content_length_ = 0;
	body_received_ = 0;
	header_bytes_ = 0;
	body_start_offset_ = 0;
}

parser::ParseResult<Request> Parser::parse(parser::InputStream& stream) {
	parser::Lexer lexer(stream);
	
	// If resuming in BODY state, skip past headers to body start position
	// This is critical for incremental parsing with buffer compaction:
	// headers remain at buffer[0...header_bytes_], body appended after
	if (state_ == BODY && body_start_offset_ > 0) {
		lexer.consume(body_start_offset_);
	}
	
	// State machine progression
	while (state_ != COMPLETE) {
		if (state_ == METHOD || state_ == PATH || state_ == VERSION) {
			parser::ParseResult<Request> result = resolve_request_line(lexer);
			if (!result.is_valid()) {
				return result;  // defer() or reject()
			}
			state_ = HEADER_NAME;
		}
		
		if (state_ == HEADER_NAME || state_ == HEADER_VALUE) {
			parser::ParseResult<Request> result = resolve_headers(lexer);
			if (!result.is_valid()) {
				return result;  // defer() or reject()
			}
			if (content_length_ > 0) {
				// Track where body starts for buffer compaction
				body_start_offset_ = lexer.position();
				state_ = BODY;
			} else {
				state_ = COMPLETE;
			}
		}
		
		if (state_ == BODY) {
			parser::ParseResult<Request> result = resolve_body(lexer);
			if (!result.is_valid()) {
				return result;  // defer() or reject()
			}
			state_ = COMPLETE;
		}
	}
	
	return parser::ParseResult<Request>::accept(request_);
}

parser::ParseResult<Request> Parser::resolve_request_line(parser::Lexer& lexer) {
	// Request-Line = Method SP Request-URI SP HTTP-Version CRLF
	
	// Parse method
	size_t checkpoint = lexer.pin();
	parser::StringView method_view = lexer.consume_while(is_alpha_pred());
	
	if (method_view.empty()) {
		if (lexer.eof()) {
			return parser::ParseResult<Request>::defer();
		}
		return parser::ParseResult<Request>::reject(
			lexer.peek_ptr(), "Invalid HTTP method");
	}
	
	request_.method = parse_method(method_view);
	if (request_.method == UNKNOWN_METHOD) {
		return parser::ParseResult<Request>::reject(
			lexer.peek_ptr(), "Unsupported HTTP method");
	}
	
	// Expect space
	if (!lexer.resolve_char(' ')) {
		if (lexer.eof()) {
			lexer.reset(checkpoint);
			return parser::ParseResult<Request>::defer();
		}
		return parser::ParseResult<Request>::reject(
			lexer.peek_ptr(), "Expected space after method");
	}
	
	// Parse path (URI)
	checkpoint = lexer.pin();
	parser::StringView path_view = lexer.consume_while(is_uri_pred(char_class_));
	
	if (path_view.empty()) {
		if (lexer.eof()) {
			lexer.reset(checkpoint);
			return parser::ParseResult<Request>::defer();
		}
		return parser::ParseResult<Request>::reject(
			lexer.peek_ptr(), "Invalid request URI");
	}
	
	request_.path = path_view;
	
	// Expect space
	if (!lexer.resolve_char(' ')) {
		if (lexer.eof()) {
			lexer.reset(checkpoint);
			return parser::ParseResult<Request>::defer();
		}
		return parser::ParseResult<Request>::reject(
			lexer.peek_ptr(), "Expected space after URI");
	}
	
	// Parse version
	checkpoint = lexer.pin();
	parser::StringView version_view = lexer.consume_until('\r');
	
	if (version_view.empty() || !lexer.resolve_string("\r\n")) {
		if (lexer.eof()) {
			lexer.reset(checkpoint);
			return parser::ParseResult<Request>::defer();
		}
		return parser::ParseResult<Request>::reject(
			lexer.peek_ptr(), "Invalid HTTP version");
	}
	
	if (!is_valid_version(version_view)) {
		return parser::ParseResult<Request>::reject(
			lexer.peek_ptr(), "Unsupported HTTP version");
	}
	
	request_.version = version_view;
	header_bytes_ += method_view.size() + path_view.size() + version_view.size() + 4; // +4 for spaces and CRLF
	
	return parser::ParseResult<Request>::accept(request_);
}

parser::ParseResult<Request> Parser::resolve_headers(parser::Lexer& lexer) {
	// Headers = *( header-field CRLF ) CRLF
	// header-field = field-name ":" OWS field-value OWS
	
	while (true) {
		// Check for empty line (end of headers)
		size_t checkpoint = lexer.pin();
		if (lexer.resolve_string("\r\n")) {
			header_bytes_ += 2;
			
			// Validate after all headers parsed
			// Reject Transfer-Encoding (we don't support chunked)
			if (request_.has_header("transfer-encoding")) {
				return parser::ParseResult<Request>::reject(
					lexer.peek_ptr(), 
					"Transfer-Encoding not supported (501 Not Implemented)");
			}
			
			// POST requires Content-Length (411 Length Required)
			// For HTTP/1.0 and HTTP/1.1, body length must be determinable
			if ((request_.method == POST) && 
			    !request_.has_header("content-length")) {
				return parser::ParseResult<Request>::reject(
					lexer.peek_ptr(),
					"Content-Length required for POST (411 Length Required)");
			}
			
			return parser::ParseResult<Request>::accept(request_);
		}
		lexer.reset(checkpoint);
		
		// Check header size limit
		if (header_bytes_ >= MAX_HEADER_SIZE) {
			return parser::ParseResult<Request>::reject(
				lexer.peek_ptr(), "Request header too large (431)");
		}
		
		// Parse header name
		checkpoint = lexer.pin();
		parser::StringView name_view = lexer.consume_while(is_token_pred(char_class_));
		
		if (name_view.empty()) {
			if (lexer.eof()) {
				lexer.reset(checkpoint);
				return parser::ParseResult<Request>::defer();
			}
			return parser::ParseResult<Request>::reject(
				lexer.peek_ptr(), "Invalid header name");
		}
		
		// Expect colon
		if (!lexer.resolve_char(':')) {
			if (lexer.eof()) {
				lexer.reset(checkpoint);
				return parser::ParseResult<Request>::defer();
			}
			return parser::ParseResult<Request>::reject(
				lexer.peek_ptr(), "Expected colon after header name");
		}
		
		// Skip optional whitespace (OWS)
		lexer.consume_while(is_space_pred(char_class_));
		
		// Parse header value (until CRLF)
		checkpoint = lexer.pin();
		parser::StringView value_view = lexer.consume_until('\r');
		
		if (!lexer.resolve_string("\r\n")) {
			if (lexer.eof()) {
				lexer.reset(checkpoint);
				return parser::ParseResult<Request>::defer();
			}
			return parser::ParseResult<Request>::reject(
				lexer.peek_ptr(), "Invalid header value");
		}
		
		// Security: Validate header value contains no CRLF or null bytes
		for (std::size_t i = 0; i < value_view.size(); ++i) {
			char c = value_view.data()[i];
			if (c == '\r' || c == '\n' || c == '\0') {
				return parser::ParseResult<Request>::reject(
					lexer.peek_ptr(), "Header value contains CRLF or null byte");
			}
		}
		
		// Security: Reject line folding (obs-fold) - check next line doesn't start with SP/HT
		if (!lexer.eof() && (lexer.peek() == ' ' || lexer.peek() == '\t')) {
			return parser::ParseResult<Request>::reject(
				lexer.peek_ptr(), "Header line folding not supported");
		}
		
		// Security: Check header size limit BEFORE storing
		std::size_t current_header_size = name_view.size() + value_view.size() + 4; // +4 for ": " and CRLF
		if (header_bytes_ + current_header_size >= MAX_HEADER_SIZE) {
			return parser::ParseResult<Request>::reject(
				lexer.peek_ptr(), "Request header too large (431)");
		}
		
		// Store header (normalized to lowercase, trim OWS)
		current_header_name_ = name_view.to_string();
		normalize_header_name(current_header_name_);
		current_header_value_ = value_view.to_string();
		
		// Trim trailing whitespace (OWS after field-value)
		while (!current_header_value_.empty() && 
		       char_class_.is_space(current_header_value_[current_header_value_.size() - 1])) {
			current_header_value_.erase(current_header_value_.size() - 1);
		}
		
		// Security: Reject duplicate Content-Length headers (request smuggling)
		if (current_header_name_ == "content-length") {
			if (request_.has_header("content-length")) {
				return parser::ParseResult<Request>::reject(
					lexer.peek_ptr(), "Duplicate Content-Length header");
			}
			if (!parse_content_length(current_header_value_, content_length_)) {
				return parser::ParseResult<Request>::reject(
					lexer.peek_ptr(), "Invalid Content-Length value");
			}
		}
		
		request_.headers[current_header_name_] = current_header_value_;
		
		header_bytes_ += current_header_size;
	}
}

parser::ParseResult<Request> Parser::resolve_body(parser::Lexer& lexer) {
	// Read body based on Content-Length
	// HTTP/1.0 requires Content-Length for request bodies
	
	if (content_length_ == 0) {
		return parser::ParseResult<Request>::accept(request_);
	}
	
	// Calculate remaining bytes to read
	std::size_t remaining = content_length_ - body_received_;
	std::size_t available = lexer.remaining();
	
	if (available < remaining) {
		// Accumulate what we have
		parser::StringView chunk = lexer.consume(available);
		request_.body.append(chunk.data(), chunk.size());
		body_received_ += available;
		return parser::ParseResult<Request>::defer();
	}
	
	// Read final chunk
	parser::StringView chunk = lexer.consume(remaining);
	request_.body.append(chunk.data(), chunk.size());
	body_received_ += remaining;
	
	return parser::ParseResult<Request>::accept(request_);
}

Method Parser::parse_method(const parser::StringView& method_str) {
	std::string method = method_str.to_string();
	
	if (method == "GET") return GET;
	if (method == "HEAD") return HEAD;
	if (method == "POST") return POST;
	if (method == "DELETE") return DELETE;
	
	return UNKNOWN_METHOD;
}

bool Parser::is_valid_version(const parser::StringView& version_str) {
	std::string version = version_str.to_string();
	return version == "HTTP/1.0" || version == "HTTP/1.1";
}

void Parser::normalize_header_name(std::string& name) {
	for (std::size_t i = 0; i < name.size(); ++i) {
		name[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[i])));
	}
}

bool Parser::parse_content_length(const std::string& value, std::size_t& out) {
	// Simple decimal parsing (no strtoul in C++98, avoid atoi)
	if (value.empty()) return false;
	
	std::size_t result = 0;
	for (std::size_t i = 0; i < value.size(); ++i) {
		if (!char_class_.is_digit(value[i])) {
			// Allow leading/trailing whitespace
			if (char_class_.is_space(value[i])) continue;
			return false;
		}
		
		std::size_t digit = static_cast<std::size_t>(value[i] - '0');
		
		// Check overflow
		if (result > (static_cast<std::size_t>(-1) / 10)) {
			return false;
		}
		result = result * 10 + digit;
	}
	
	out = result;
	return true;
}

std::size_t Parser::consumed_bytes() const {
	// Protected Header Zone strategy:
	// Headers occupy buffer[0...header_bytes] and MUST NOT be overwritten
	// (StringView pointers target this region)
	// 
	// During body parsing, we treat header_bytes as the "write cursor reset point"
	// After copying body chunk to request_.body, Connection resets input_filled_ = header_bytes
	// Next recv() appends at buffer[header_bytes], overwriting old body (safe)
	// 
	// Return header_bytes to indicate: "Safe to discard everything AFTER this offset"
	if (state_ == BODY) {
		// Body phase: return protected zone size
		// Connection will reset input_filled_ to this value
		return header_bytes_;
	}
	// Not in body phase: nothing to compact
	return 0;
}

} // namespace http
