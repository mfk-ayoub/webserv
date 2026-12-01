#include "config/Parser.hpp"

// Forward declarations
static void test_unclosed_array();
static void test_mismatched_brackets();
static void test_invalid_boolean();
static void test_empty_key();
static void test_missing_equals();
static void test_invalid_value_type();
static void test_unclosed_table_header();
static void test_invalid_array_syntax();
static void test_sign_without_digits();
static void test_array_table_single_bracket();
static void test_unterminated_quoted_key();
static void test_get_table_keys_optimization();
static void test_has_key_before_get();
#include "parser/InputStream.hpp"
#include <iostream>
#include <cstring>
#include <cassert>

// Negative test cases - proving error handling paths

static void test_unclosed_array() {
	std::cout << "test_unclosed_array... ";
	
	const char* toml_content = "ports = [8080, 8081\n";  // Missing ]
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_mismatched_brackets() {
	std::cout << "test_mismatched_brackets... ";
	
	const char* toml_content = "[server]]\n";  // Extra ]
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_invalid_boolean() {
	std::cout << "test_invalid_boolean... ";
	
	const char* toml_content = "enabled = truee\n";  // Typo in boolean
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_empty_key() {
	std::cout << "test_empty_key... ";
	
	const char* toml_content = "= 42\n";  // No key before =
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_missing_equals() {
	std::cout << "test_missing_equals... ";
	
	const char* toml_content = "port 8080\n";  // Missing = between key and value
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_invalid_value_type() {
	std::cout << "test_invalid_value_type... ";
	
	const char* toml_content = "value = @invalid\n";  // Invalid character
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_unclosed_table_header() {
	std::cout << "test_unclosed_table_header... ";
	
	const char* toml_content = "[server\nport = 8080\n";  // Missing ]
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_invalid_array_syntax() {
	std::cout << "test_invalid_array_syntax... ";
	
	const char* toml_content = "ports = [8080, , 8082]\n";  // Double comma
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_sign_without_digits() {
	std::cout << "test_sign_without_digits... ";
	
	const char* toml_content = "value = +\n";  // Sign but no digits
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_array_table_single_bracket() {
	std::cout << "test_array_table_single_bracket... ";
	
	const char* toml_content = "[[routes]\npath = \"/api\"\n";  // Missing second [
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_unterminated_quoted_key() {
	std::cout << "test_unterminated_quoted_key... ";
	
	const char* toml_content = "\"incomplete = 42\n";  // Missing closing quote on key
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_get_table_keys_optimization() {
	std::cout << "test_get_table_keys_optimization... ";
	
	// Test that get_table_keys correctly filters by prefix
	const char* toml_content = 
		"global_value = 1\n"
		"[server]\n"
		"port = 8080\n"
		"host = \"localhost\"\n"
		"[database]\n"
		"port = 5432\n";
	
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	
	// Get only server keys (sorted alphabetically in std::map)
	std::vector<std::string> server_keys = result.value().get_table_keys("server");
	assert(server_keys.size() == 2);
	assert(server_keys[0] == "server.host");   // Alphabetically first
	assert(server_keys[1] == "server.port");   // Alphabetically second
	
	// Get all keys (empty prefix)
	std::vector<std::string> all_keys = result.value().get_table_keys("");
	assert(all_keys.size() == 4);  // database.port, global_value, server.host, server.port (sorted)
	
	std::cout << "OK" << std::endl;
}

static void test_has_key_before_get() {
	std::cout << "test_has_key_before_get... ";
	
	const char* toml_content = "port = 8080\n";
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	
	// Safe pattern: check before access
	if (result.value().has_key("port")) {
		const config::Value& port = result.value().get("port");
		assert(port.int_value == 8080);
	} else {
		assert(false);  // Should not reach
	}
	
	// Missing key returns empty_value (int_value = 0)
	assert(!result.value().has_key("missing"));
	const config::Value& missing = result.value().get("missing");
	assert(missing.type == config::VALUE_STRING);  // Default constructed
	assert(missing.int_value == 0);
	assert(missing.str_value.empty());
	
	std::cout << "OK" << std::endl;
}

int main() {
	std::cout << "Running TOML Negative Tests...\n" << std::endl;
	
	test_unclosed_array();
	test_mismatched_brackets();
	test_invalid_boolean();
	test_empty_key();
	test_missing_equals();
	test_invalid_value_type();
	test_unclosed_table_header();
	test_invalid_array_syntax();
	test_sign_without_digits();
	test_array_table_single_bracket();
	test_unterminated_quoted_key();
	test_get_table_keys_optimization();
	test_has_key_before_get();
	
	std::cout << "\nAll TOML negative tests passed!" << std::endl;
	return 0;
}
