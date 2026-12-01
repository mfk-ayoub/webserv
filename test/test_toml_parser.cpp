#include "config/Parser.hpp"

#include "parser/InputStream.hpp"
#include <iostream>
#include <cstring>
#include <cassert>

// Forward declarations
static void test_simple_key_value();
static void test_string_value();
static void test_boolean_values();
static void test_array_value();
static void test_table_header();
static void test_comments();
static void test_dotted_keys();
static void test_empty_lines_and_whitespace();
static void test_invalid_syntax();
static void test_unterminated_string();
static void test_negative_integers();
static void test_array_of_tables();

// Test helpers
static void test_simple_key_value() {
	std::cout << "test_simple_key_value... ";
	
	const char* toml_content = "port = 8080\n";
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	assert(result.value().has_key("port"));
	
	const config::Value& port_val = result.value().get("port");
	assert(port_val.type == config::VALUE_INTEGER);
	assert(port_val.int_value == 8080);
	
	std::cout << "OK" << std::endl;
}

static void test_string_value() {
	std::cout << "test_string_value... ";
	
	const char* toml_content = "host = \"localhost\"\n";
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	assert(result.value().has_key("host"));
	
	const config::Value& host_val = result.value().get("host");
	assert(host_val.type == config::VALUE_STRING);
	assert(host_val.str_value == "localhost");
	
	std::cout << "OK" << std::endl;
}

static void test_boolean_values() {
	std::cout << "test_boolean_values... ";
	
	const char* toml_content = 
		"enabled = true\n"
		"disabled = false\n";
	
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	
	const config::Value& enabled = result.value().get("enabled");
	assert(enabled.type == config::VALUE_BOOLEAN);
	assert(enabled.bool_value == true);
	
	const config::Value& disabled = result.value().get("disabled");
	assert(disabled.type == config::VALUE_BOOLEAN);
	assert(disabled.bool_value == false);
	
	std::cout << "OK" << std::endl;
}

static void test_array_value() {
	std::cout << "test_array_value... ";
	
	const char* toml_content = "ports = [8080, 8081, 8082]\n";
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	assert(result.value().has_key("ports"));
	
	const config::Value& ports = result.value().get("ports");
	assert(ports.type == config::VALUE_ARRAY);
	assert(ports.array_value.size() == 3);
	assert(ports.array_value[0].int_value == 8080);
	assert(ports.array_value[1].int_value == 8081);
	assert(ports.array_value[2].int_value == 8082);
	
	std::cout << "OK" << std::endl;
}

static void test_table_header() {
	std::cout << "test_table_header... ";
	
	const char* toml_content = 
		"[server]\n"
		"port = 8080\n"
		"host = \"localhost\"\n";
	
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	assert(result.value().has_key("server.port"));
	assert(result.value().has_key("server.host"));
	
	const config::Value& port = result.value().get("server.port");
	assert(port.type == config::VALUE_INTEGER);
	assert(port.int_value == 8080);
	
	const config::Value& host = result.value().get("server.host");
	assert(host.type == config::VALUE_STRING);
	assert(host.str_value == "localhost");
	
	std::cout << "OK" << std::endl;
}

static void test_comments() {
	std::cout << "test_comments... ";
	
	const char* toml_content = 
		"# This is a comment\n"
		"port = 8080  # inline comment\n"
		"# Another comment\n"
		"host = \"localhost\"\n";
	
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	assert(result.value().has_key("port"));
	assert(result.value().has_key("host"));
	
	std::cout << "OK" << std::endl;
}

static void test_dotted_keys() {
	std::cout << "test_dotted_keys... ";
	
	const char* toml_content = "server.http.port = 8080\n";
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	assert(result.value().has_key("server.http.port"));
	
	const config::Value& port = result.value().get("server.http.port");
	assert(port.type == config::VALUE_INTEGER);
	assert(port.int_value == 8080);
	
	std::cout << "OK" << std::endl;
}

static void test_empty_lines_and_whitespace() {
	std::cout << "test_empty_lines_and_whitespace... ";
	
	const char* toml_content = 
		"\n"
		"  port  =  8080  \n"
		"\n"
		"    host   =   \"localhost\"   \n"
		"\n";
	
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	assert(result.value().has_key("port"));
	assert(result.value().has_key("host"));
	
	std::cout << "OK" << std::endl;
}

static void test_invalid_syntax() {
	std::cout << "test_invalid_syntax... ";
	
	const char* toml_content = "port = \n";  // Missing value
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_unterminated_string() {
	std::cout << "test_unterminated_string... ";
	
	const char* toml_content = "host = \"localhost\n";  // Missing closing quote
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_invalid());
	
	std::cout << "OK" << std::endl;
}

static void test_negative_integers() {
	std::cout << "test_negative_integers... ";
	
	const char* toml_content = 
		"positive = +42\n"
		"negative = -100\n"
		"zero = 0\n";
	
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	
	const config::Value& positive = result.value().get("positive");
	assert(positive.int_value == 42);
	
	const config::Value& negative = result.value().get("negative");
	assert(negative.int_value == -100);
	
	const config::Value& zero = result.value().get("zero");
	assert(zero.int_value == 0);
	
	std::cout << "OK" << std::endl;
}

static void test_array_of_tables() {
	std::cout << "test_array_of_tables... ";
	
	const char* toml_content = 
		"[[routes]]\n"
		"path = \"/api\"\n"
		"method = \"GET\"\n"
		"\n"
		"[[routes]]\n"
		"path = \"/admin\"\n"
		"method = \"POST\"\n";
	
	parser::InputStream stream(toml_content, std::strlen(toml_content));
	
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	assert(result.is_valid());
	
	// Check first route
	assert(result.value().has_key("routes.0.path"));
	assert(result.value().has_key("routes.0.method"));
	
	const config::Value& path0 = result.value().get("routes.0.path");
	assert(path0.type == config::VALUE_STRING);
	assert(path0.str_value == "/api");
	
	const config::Value& method0 = result.value().get("routes.0.method");
	assert(method0.type == config::VALUE_STRING);
	assert(method0.str_value == "GET");
	
	// Check second route
	assert(result.value().has_key("routes.1.path"));
	assert(result.value().has_key("routes.1.method"));
	
	const config::Value& path1 = result.value().get("routes.1.path");
	assert(path1.type == config::VALUE_STRING);
	assert(path1.str_value == "/admin");
	
	const config::Value& method1 = result.value().get("routes.1.method");
	assert(method1.type == config::VALUE_STRING);
	assert(method1.str_value == "POST");
	
	std::cout << "OK" << std::endl;
}

int main() {
	std::cout << "Running TOML Parser tests...\n" << std::endl;
	
	test_simple_key_value();
	test_string_value();
	test_boolean_values();
	test_array_value();
	test_table_header();
	test_comments();
	test_dotted_keys();
	test_empty_lines_and_whitespace();
	test_invalid_syntax();
	test_unterminated_string();
	test_negative_integers();
	test_array_of_tables();
	
	std::cout << "\nAll TOML parser tests passed!" << std::endl;
	return 0;
}
