#include "config/Parser.hpp"
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace config {

// Helper functors for Lexer::consume_while
struct is_bare_key_pred {
	const TOMLCharClass& cc;
	explicit is_bare_key_pred(const TOMLCharClass& char_class) : cc(char_class) {}
	bool operator()(char c) const { return cc.is_bare_key_char(c); }
};

struct is_digit_pred {
	const TOMLCharClass& cc;
	explicit is_digit_pred(const TOMLCharClass& char_class) : cc(char_class) {}
	bool operator()(char c) const { return cc.is_digit(c); }
};

Parser::Parser() 
	: char_class_()
	, document_()
	, table_path_()
	, array_table_counts_()
	, line_number_(1) {}

parser::ParseResult<Document> Parser::parse(parser::InputStream& stream) {
	parser::Lexer lexer(stream);
	
	parser::ParseResult<bool> result = parse_document(lexer);
	
	if (result.is_invalid()) {
		return parser::ParseResult<Document>::reject(
			result.error_position(), result.error_message());
	}
	
	if (result.is_partial()) {
		return parser::ParseResult<Document>::defer();
	}
	
	return parser::ParseResult<Document>::accept(document_);
}

parser::ParseResult<bool> Parser::parse_document(parser::Lexer& lexer) {
	// Document = *( line )
	
	while (!lexer.eof()) {
		skip_whitespace_and_comments(lexer);
		
		if (lexer.eof()) {
			break;
		}
		
		parser::ParseResult<bool> result = resolve_line(lexer);
		if (!result.is_valid()) {
			return result;
		}
	}
	
	return parser::ParseResult<bool>::accept(true);
}

parser::ParseResult<bool> Parser::resolve_line(parser::Lexer& lexer) {
	// line = ( table-header | array-table-header | key-value ) newline | newline
	
	skip_whitespace_and_comments(lexer);
	
	if (is_newline(lexer.peek())) {
		lexer.consume(1);
		++line_number_;
		return parser::ParseResult<bool>::accept(true);
	}
	
	if (lexer.peek() == '[') {
		// Check for array-of-tables [[...]]
		if (lexer.remaining() >= 2 && lexer.peek_ptr()[1] == '[') {
			parser::ParseResult<bool> result = resolve_array_table_header(lexer);
			if (!result.is_valid()) {
				return result;
			}
		} else {
			parser::ParseResult<bool> result = resolve_table_header(lexer);
			if (!result.is_valid()) {
				return result;
			}
		}
	} else {
		parser::ParseResult<bool> result = resolve_key_value(lexer);
		if (!result.is_valid()) {
			return result;
		}
	}
	
	skip_whitespace_and_comments(lexer);
	
	// Expect newline or EOF
	if (!lexer.eof() && !is_newline(lexer.peek())) {
		return parser::ParseResult<bool>::reject(
			lexer.peek_ptr(), "Expected newline after entry");
	}
	
	if (is_newline(lexer.peek())) {
		lexer.consume(1);
		++line_number_;
	}
	
	return parser::ParseResult<bool>::accept(true);
}

parser::ParseResult<bool> Parser::resolve_table_header(parser::Lexer& lexer) {
	// table-header = "[" key "]"
	
	if (!lexer.resolve_char('[')) {
		return parser::ParseResult<bool>::reject(
			lexer.peek_ptr(), "Expected '['");
	}
	
	skip_whitespace_and_comments(lexer);
	
	parser::ParseResult<std::string> key_result = resolve_dotted_key(lexer);
	if (!key_result.is_valid()) {
		return parser::ParseResult<bool>::reject(
			key_result.error_position(), key_result.error_message());
	}
	
	skip_whitespace_and_comments(lexer);
	
	if (!lexer.resolve_char(']')) {
		return parser::ParseResult<bool>::reject(
			lexer.peek_ptr(), "Expected ']'");
	}
	
	// Update table path (stack)
	table_path_.clear();
	table_path_.push_back(key_result.value());
	
	return parser::ParseResult<bool>::accept(true);
}

parser::ParseResult<bool> Parser::resolve_array_table_header(parser::Lexer& lexer) {
	// array-table-header = "[[" key "]]"
	
	if (!lexer.resolve_char('[') || !lexer.resolve_char('[')) {
		return parser::ParseResult<bool>::reject(
			lexer.peek_ptr(), "Expected '[['");
	}
	
	skip_whitespace_and_comments(lexer);
	
	parser::ParseResult<std::string> key_result = resolve_dotted_key(lexer);
	if (!key_result.is_valid()) {
		return parser::ParseResult<bool>::reject(
			key_result.error_position(), key_result.error_message());
	}
	
	skip_whitespace_and_comments(lexer);
	
	if (!lexer.resolve_char(']') || !lexer.resolve_char(']')) {
		return parser::ParseResult<bool>::reject(
			lexer.peek_ptr(), "Expected ']]'");
	}
	
	// Array-of-tables: track count and use indexed path
	std::string base_key = key_result.value();
	
	// Check if this is a nested array-of-table (e.g., "server.routes")
	// If "server" was seen as an array-of-table, we need to nest under its current index
	std::string resolved_key = base_key;
	std::size_t dot_pos = base_key.find('.');
	if (dot_pos != std::string::npos) {
		std::string parent_key = base_key.substr(0, dot_pos);
		std::string rest = base_key.substr(dot_pos + 1);
		
		// If parent was an array-of-table, use its current indexed prefix
		if (!current_parent_prefix_.empty() && 
		    current_parent_prefix_.compare(0, parent_key.length(), parent_key) == 0) {
			// Replace parent with its indexed version
			resolved_key = current_parent_prefix_ + "." + rest;
		}
	}
	
	int& count = array_table_counts_[resolved_key];
	
	// Build indexed table path
	std::ostringstream oss;
	oss << resolved_key << "." << count;
	
	table_path_.clear();
	table_path_.push_back(oss.str());
	
	// If this is a top-level array-of-table (no dots in original base_key), 
	// update current_parent_prefix for nested tables
	if (dot_pos == std::string::npos) {
		current_parent_prefix_ = oss.str();  // e.g., "server.0"
	}
	
	++count;
	
	return parser::ParseResult<bool>::accept(true);
}

parser::ParseResult<bool> Parser::resolve_key_value(parser::Lexer& lexer) {
	// key-value = key "=" value
	
	parser::ParseResult<std::string> key_result = resolve_dotted_key(lexer);
	if (!key_result.is_valid()) {
		return parser::ParseResult<bool>::reject(
			key_result.error_position(), key_result.error_message());
	}
	
	skip_whitespace_and_comments(lexer);
	
	if (!lexer.resolve_char('=')) {
		return parser::ParseResult<bool>::reject(
			lexer.peek_ptr(), "Expected '=' after key");
	}
	
	skip_whitespace_and_comments(lexer);
	
	parser::ParseResult<Value> value_result = resolve_value(lexer);
	if (!value_result.is_valid()) {
		return parser::ParseResult<bool>::reject(
			value_result.error_position(), value_result.error_message());
	}
	
	// Store in document with full path
	std::string full_key = build_full_key(key_result.value());
	document_.set(full_key, value_result.value());
	
	return parser::ParseResult<bool>::accept(true);
}

parser::ParseResult<std::string> Parser::resolve_key(parser::Lexer& lexer) {
	// key = bare-key | quoted-key
	// bare-key = 1*( ALPHA / DIGIT / "_" / "-" )
	
	if (lexer.peek() == '"') {
		// Quoted key (simplified: just consume until closing quote)
		lexer.consume(1);  // Opening quote
		parser::StringView key_view = lexer.consume_until('"');
		if (!lexer.resolve_char('"')) {
			return parser::ParseResult<std::string>::reject(
				lexer.peek_ptr(), "Unterminated quoted key");
		}
		return parser::ParseResult<std::string>::accept(key_view.to_string());
	}
	
	// Bare key
	parser::StringView key_view = lexer.consume_while(is_bare_key_pred(char_class_));
	
	if (key_view.empty()) {
		return parser::ParseResult<std::string>::reject(
			lexer.peek_ptr(), "Expected key");
	}
	
	return parser::ParseResult<std::string>::accept(key_view.to_string());
}

parser::ParseResult<std::string> Parser::resolve_dotted_key(parser::Lexer& lexer) {
	// dotted-key = key *( "." key )
	
	parser::ParseResult<std::string> first_key = resolve_key(lexer);
	if (!first_key.is_valid()) {
		return first_key;
	}
	
	std::string full_key = first_key.value();
	
	while (lexer.peek() == '.') {
		lexer.consume(1);
		skip_whitespace_and_comments(lexer);
		
		parser::ParseResult<std::string> next_key = resolve_key(lexer);
		if (!next_key.is_valid()) {
			return next_key;
		}
		
		full_key += ".";
		full_key += next_key.value();
		
		skip_whitespace_and_comments(lexer);
	}
	
	return parser::ParseResult<std::string>::accept(full_key);
}

parser::ParseResult<Value> Parser::resolve_value(parser::Lexer& lexer) {
	// value = string | integer | boolean | array
	
	char c = lexer.peek();
	
	if (c == '"') {
		return resolve_string(lexer);
	}
	
	if (c == '[') {
		return resolve_array(lexer);
	}
	
	if (c == 't' || c == 'f') {
		return resolve_boolean(lexer);
	}
	
	if (char_class_.is_digit(c) || c == '-' || c == '+') {
		return resolve_integer(lexer);
	}
	
	return parser::ParseResult<Value>::reject(
		lexer.peek_ptr(), "Invalid value");
}

parser::ParseResult<Value> Parser::resolve_string(parser::Lexer& lexer) {
	// string = '"' *CHAR '"'
	
	if (!lexer.resolve_char('"')) {
		return parser::ParseResult<Value>::reject(
			lexer.peek_ptr(), "Expected opening quote");
	}
	
	parser::StringView str_view = lexer.consume_until('"');
	
	if (!lexer.resolve_char('"')) {
		return parser::ParseResult<Value>::reject(
			lexer.peek_ptr(), "Unterminated string");
	}
	
	Value val;
	val.type = VALUE_STRING;
	val.str_value = str_view.to_string();
	
	return parser::ParseResult<Value>::accept(val);
}

parser::ParseResult<Value> Parser::resolve_integer(parser::Lexer& lexer) {
	// integer = [ "+" | "-" ] 1*DIGIT
	
	bool negative = false;
	if (lexer.peek() == '-') {
		negative = true;
		lexer.consume(1);
	} else if (lexer.peek() == '+') {
		lexer.consume(1);
	}
	
	parser::StringView digits = lexer.consume_while(is_digit_pred(char_class_));
	
	if (digits.empty()) {
		return parser::ParseResult<Value>::reject(
			lexer.peek_ptr(), "Expected digits");
	}
	
	// Simple decimal parsing
	int result = 0;
	for (std::size_t i = 0; i < digits.size(); ++i) {
		result = result * 10 + (digits[i] - '0');
	}
	
	if (negative) {
		result = -result;
	}
	
	Value val;
	val.type = VALUE_INTEGER;
	val.int_value = result;
	
	return parser::ParseResult<Value>::accept(val);
}

parser::ParseResult<Value> Parser::resolve_boolean(parser::Lexer& lexer) {
	// boolean = "true" | "false"
	
	if (lexer.resolve_string("true")) {
		Value val;
		val.type = VALUE_BOOLEAN;
		val.bool_value = true;
		return parser::ParseResult<Value>::accept(val);
	}
	
	if (lexer.resolve_string("false")) {
		Value val;
		val.type = VALUE_BOOLEAN;
		val.bool_value = false;
		return parser::ParseResult<Value>::accept(val);
	}
	
	return parser::ParseResult<Value>::reject(
		lexer.peek_ptr(), "Expected 'true' or 'false'");
}

parser::ParseResult<Value> Parser::resolve_array(parser::Lexer& lexer) {
	// array = "[" [ value *( "," value ) ] "]"
	
	if (!lexer.resolve_char('[')) {
		return parser::ParseResult<Value>::reject(
			lexer.peek_ptr(), "Expected '['");
	}
	
	Value array_val;
	array_val.type = VALUE_ARRAY;
	
	skip_whitespace_and_comments(lexer);
	
	// Empty array
	if (lexer.peek() == ']') {
		lexer.consume(1);
		return parser::ParseResult<Value>::accept(array_val);
	}
	
	// Parse elements
	while (true) {
		parser::ParseResult<Value> elem = resolve_value(lexer);
		if (!elem.is_valid()) {
			return elem;
		}
		
		array_val.array_value.push_back(elem.value());
		
		skip_whitespace_and_comments(lexer);
		
		if (lexer.peek() == ']') {
			lexer.consume(1);
			break;
		}
		
		if (!lexer.resolve_char(',')) {
			return parser::ParseResult<Value>::reject(
				lexer.peek_ptr(), "Expected ',' or ']'");
		}
		
		skip_whitespace_and_comments(lexer);
	}
	
	return parser::ParseResult<Value>::accept(array_val);
}

void Parser::skip_whitespace_and_comments(parser::Lexer& lexer) {
	while (!lexer.eof()) {
		char c = lexer.peek();
		
		if (c == ' ' || c == '\t') {
			lexer.consume(1);
			continue;
		}
		
		if (c == '#') {
			// Comment until newline
			lexer.consume_until('\n');
			continue;
		}
		
		break;
	}
}

std::string Parser::build_full_key(const std::string& key) const {
	if (table_path_.empty()) {
		return key;
	}
	return table_path_[0] + "." + key;
}

bool Parser::is_newline(char c) const {
	return c == '\n' || c == '\r';
}

} // namespace config
