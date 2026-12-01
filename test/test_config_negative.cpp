#include "config/Parser.hpp"
#include "config/Document.hpp"
#include "config/Config.hpp"
#include "parser/InputStream.hpp"
#include <iostream>
#include <cassert>
#include <cstring>
#include <cstdlib>
#include <stdexcept>

// Test: Missing server block
static void test_missing_server() {
	std::cout << "test_missing_server... ";
	
	const char* toml = "max_connections = 512\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	try {
		config::load_config(result.value());
		std::cerr << "FAIL - should throw on missing server" << std::endl;
		exit(1);
	} catch (const std::runtime_error& e) {
		std::string msg = e.what();
		assert(msg.find("at least one server") != std::string::npos);
	}
	
	std::cout << "PASS" << std::endl;
}

// Test: Invalid root path
static void test_invalid_root_path() {
	std::cout << "test_invalid_root_path... ";
	
	const char* toml = 
		"[server]\n"
		"port = 8080\n"
		"root = \"/nonexistent/path/that/does/not/exist\"\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	try {
		config::load_config(result.value());
		std::cerr << "FAIL - should throw on invalid root path" << std::endl;
		exit(1);
	} catch (const std::runtime_error& e) {
		std::string msg = e.what();
		assert(msg.find("does not exist") != std::string::npos);
	}
	
	std::cout << "PASS" << std::endl;
}

// Test: Unsupported method in config (HEAD not supported)
static void test_unsupported_method() {
	std::cout << "test_unsupported_method... ";
	
	const char* toml = 
		"[server]\n"
		"port = 8080\n"
		"[[server.routes]]\n"
		"path = \"/\"\n"
		"methods = [\"GET\", \"HEAD\", \"POST\"]\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	// Should not throw - HEAD is silently ignored, only GET and POST added
	config::GlobalConfig cfg = config::load_config(result.value());
	
	const config::RouteConfig& route = cfg.servers[0].routes[0];
	assert(route.methods.size() == 2);  // GET and POST only
	assert(route.methods.count(http::GET) == 1);
	assert(route.methods.count(http::POST) == 1);
	
	std::cout << "PASS" << std::endl;
}

// Test: Route with no methods specified (should default to GET)
static void test_route_no_methods_specified() {
	std::cout << "test_route_no_methods_specified... ";
	
	const char* toml = 
		"[server]\n"
		"port = 8080\n"
		"[[server.routes]]\n"
		"path = \"/api\"\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	config::GlobalConfig cfg = config::load_config(result.value());
	
	const config::RouteConfig& route = cfg.servers[0].routes[0];
	assert(route.methods.size() == 1);
	assert(route.methods.count(http::GET) == 1);
	
	std::cout << "PASS" << std::endl;
}

// Test: Empty methods array (should default to GET)
static void test_empty_methods_array() {
	std::cout << "test_empty_methods_array... ";
	
	const char* toml = 
		"[server]\n"
		"port = 8080\n"
		"[[server.routes]]\n"
		"path = \"/empty\"\n"
		"methods = []\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	config::GlobalConfig cfg = config::load_config(result.value());
	
	const config::RouteConfig& route = cfg.servers[0].routes[0];
	assert(route.methods.size() == 1);
	assert(route.methods.count(http::GET) == 1);
	
	std::cout << "PASS" << std::endl;
}

// Test: Invalid method type in array (non-string)
static void test_invalid_method_type() {
	std::cout << "test_invalid_method_type... ";
	
	const char* toml = 
		"[server]\n"
		"port = 8080\n"
		"[[server.routes]]\n"
		"path = \"/bad\"\n"
		"methods = [\"GET\", 123, \"POST\"]\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	// Should not throw - non-string values silently ignored
	config::GlobalConfig cfg = config::load_config(result.value());
	
	const config::RouteConfig& route = cfg.servers[0].routes[0];
	assert(route.methods.size() == 2);  // Only GET and POST
	assert(route.methods.count(http::GET) == 1);
	assert(route.methods.count(http::POST) == 1);
	
	std::cout << "PASS" << std::endl;
}

// Test: Completely unknown method strings
static void test_unknown_method_strings() {
	std::cout << "test_unknown_method_strings... ";
	
	const char* toml = 
		"[server]\n"
		"port = 8080\n"
		"[[server.routes]]\n"
		"path = \"/unknown\"\n"
		"methods = [\"PATCH\", \"OPTIONS\", \"TRACE\"]\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	// Should not throw - unknown methods ignored, defaults to GET
	config::GlobalConfig cfg = config::load_config(result.value());
	
	const config::RouteConfig& route = cfg.servers[0].routes[0];
	assert(route.methods.size() == 1);  // Default to GET
	assert(route.methods.count(http::GET) == 1);
	
	std::cout << "PASS" << std::endl;
}

// Test: Multiple routes with mixed valid/invalid methods
static void test_multiple_routes_mixed_methods() {
	std::cout << "test_multiple_routes_mixed_methods... ";
	
	const char* toml = 
		"[server]\n"
		"port = 8080\n"
		"[[server.routes]]\n"
		"path = \"/valid\"\n"
		"methods = [\"GET\", \"POST\"]\n"
		"[[server.routes]]\n"
		"path = \"/mixed\"\n"
		"methods = [\"GET\", \"HEAD\", \"OPTIONS\"]\n"
		"[[server.routes]]\n"
		"path = \"/delete\"\n"
		"methods = [\"DELETE\"]\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	config::GlobalConfig cfg = config::load_config(result.value());
	
	assert(cfg.servers[0].routes.size() == 3);
	
	// Route 0: GET, POST
	assert(cfg.servers[0].routes[0].methods.size() == 2);
	assert(cfg.servers[0].routes[0].methods.count(http::GET) == 1);
	assert(cfg.servers[0].routes[0].methods.count(http::POST) == 1);
	
	// Route 1: GET only (HEAD/OPTIONS ignored)
	assert(cfg.servers[0].routes[1].methods.size() == 1);
	assert(cfg.servers[0].routes[1].methods.count(http::GET) == 1);
	
	// Route 2: DELETE only
	assert(cfg.servers[0].routes[2].methods.size() == 1);
	assert(cfg.servers[0].routes[2].methods.count(http::DELETE) == 1);
	
	std::cout << "PASS" << std::endl;
}

// Test: Server with minimal config (port only, should use defaults)
static void test_server_defaults() {
	std::cout << "test_server_defaults... ";
	
	const char* toml = 
		"[server]\n"
		"port = 9999\n";  // At least port is needed for detection
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	config::GlobalConfig cfg = config::load_config(result.value());
	
	assert(cfg.servers.size() == 1);
	assert(cfg.servers[0].listen.size() == 1);
	assert(cfg.servers[0].listen[0] == "0.0.0.0:9999");  // Custom port, default host
	assert(cfg.servers[0].timeout == 30);
	assert(cfg.servers[0].max_body_size == 1048576);
	assert(cfg.servers[0].root == ".");  // Default root
	
	std::cout << "PASS" << std::endl;
}

// Test: Type mismatch - string timeout
static void test_type_mismatch_timeout() {
	std::cout << "test_type_mismatch_timeout... ";
	
	const char* toml = 
		"[server]\n"
		"port = 8080\n"
		"timeout = \"30s\"\n";  // String instead of integer
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	try {
		config::load_config(result.value());
		std::cerr << "FAIL - should throw on string timeout" << std::endl;
		exit(1);
	} catch (const std::runtime_error& e) {
		std::string msg = e.what();
		assert(msg.find("expected integer") != std::string::npos);
		assert(msg.find("timeout") != std::string::npos);
	}
	
	std::cout << "PASS" << std::endl;
}

// Test: Negative timeout
static void test_negative_timeout() {
	std::cout << "test_negative_timeout... ";
	
	const char* toml = 
		"[server]\n"
		"port = 8080\n"
		"timeout = -5\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	try {
		config::load_config(result.value());
		std::cerr << "FAIL - should throw on negative timeout" << std::endl;
		exit(1);
	} catch (const std::runtime_error& e) {
		std::string msg = e.what();
		assert(msg.find("must be positive") != std::string::npos);
	}
	
	std::cout << "PASS" << std::endl;
}

// Test: Invalid port range
static void test_invalid_port() {
	std::cout << "test_invalid_port... ";
	
	const char* toml = 
		"[server]\n"
		"port = 99999\n";  // > 65535
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	try {
		config::load_config(result.value());
		std::cerr << "FAIL - should throw on invalid port" << std::endl;
		exit(1);
	} catch (const std::runtime_error& e) {
		std::string msg = e.what();
		assert(msg.find("1-65535") != std::string::npos);
	}
	
	std::cout << "PASS" << std::endl;
}

// Test: Negative max_body_size
static void test_negative_max_body_size() {
	std::cout << "test_negative_max_body_size... ";
	
	const char* toml = 
		"[server]\n"
		"port = 8080\n"
		"max_body_size = -1\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	try {
		config::load_config(result.value());
		std::cerr << "FAIL - should throw on negative max_body_size" << std::endl;
		exit(1);
	} catch (const std::runtime_error& e) {
		std::string msg = e.what();
		assert(msg.find("cannot be negative") != std::string::npos);
	}
	
	std::cout << "PASS" << std::endl;
}

// Test: Out of range max_connections
static void test_invalid_max_connections() {
	std::cout << "test_invalid_max_connections... ";
	
	const char* toml = 
		"max_connections = 200000\n"  // > 100000
		"[server]\n"
		"port = 8080\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	
	try {
		config::load_config(result.value());
		std::cerr << "FAIL - should throw on invalid max_connections" << std::endl;
		exit(1);
	} catch (const std::runtime_error& e) {
		std::string msg = e.what();
		assert(msg.find("1-100000") != std::string::npos);
	}
	
	std::cout << "PASS" << std::endl;
}

// Test: Array index gaps (routes.0, routes.2 without routes.1)
static void test_array_index_gap() {
	std::cout << "test_array_index_gap... ";
	
	// Manually construct Document with gap
	config::Document doc;
	
	config::Value port_val;
	port_val.type = config::VALUE_INTEGER;
	port_val.int_value = 8080;
	doc.set("server.port", port_val);
	
	// Route 0
	config::Value path0;
	path0.type = config::VALUE_STRING;
	path0.str_value = "/";
	doc.set("server.routes.0.path", path0);
	
	// Route 2 (skip 1 - gap!)
	config::Value path2;
	path2.type = config::VALUE_STRING;
	path2.str_value = "/api";
	doc.set("server.routes.2.path", path2);
	
	try {
		config::load_config(doc);
		std::cerr << "FAIL - should throw on array index gap" << std::endl;
		exit(1);
	} catch (const std::runtime_error& e) {
		std::string msg = e.what();
		assert(msg.find("gap") != std::string::npos);
	}
	
	std::cout << "PASS" << std::endl;
}

int main() {
	try {
		test_missing_server();
		test_invalid_root_path();
		test_unsupported_method();
		test_route_no_methods_specified();
		test_empty_methods_array();
		test_invalid_method_type();
		test_unknown_method_strings();
		test_multiple_routes_mixed_methods();
		test_server_defaults();
		test_type_mismatch_timeout();
		test_negative_timeout();
		test_invalid_port();
		test_negative_max_body_size();
		test_invalid_max_connections();
		test_array_index_gap();
		
		std::cout << "\n✓ All negative config tests passed!" << std::endl;
		return 0;
	} catch (const std::exception& e) {
		std::cerr << "\nTest failed unexpectedly: " << e.what() << std::endl;
		return 1;
	}
}
