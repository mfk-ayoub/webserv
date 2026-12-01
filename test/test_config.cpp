#include "config/Parser.hpp"
#include "config/Document.hpp"
#include "config/Config.hpp"
#include "parser/InputStream.hpp"
#include <iostream>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

// Helper: Read file to string
static std::string read_file(const char* path) {
	std::ifstream file(path);
	if (!file) {
		throw std::runtime_error("Cannot open file");
	}
	std::ostringstream oss;
	oss << file.rdbuf();
	return oss.str();
}

static void test_load_example_config() {
	std::cout << "test_load_example_config... ";
	
	std::string toml_content = read_file("test/example.toml");
	parser::InputStream stream(toml_content.c_str(), toml_content.size());
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	config::Document doc = result.value();
	
	config::GlobalConfig cfg = config::load_config(doc);
	
	// Validate global config
	assert(cfg.max_connections == 1024);
	assert(cfg.servers.size() == 1);
	
	// Validate server config
	const config::ServerConfig& server = cfg.servers[0];
	assert(server.listen.size() == 1);
	assert(server.listen[0] == "0.0.0.0:8080");
	assert(server.root == "test/www");
	assert(server.index == "index.html");
	assert(server.timeout == 30);
	assert(server.max_body_size == 1048576);
	
	// Validate routes
	assert(server.routes.size() == 3);
	
	// Route 0: root
	const config::RouteConfig& route0 = server.routes[0];
	assert(route0.path == "/");
	assert(route0.methods.size() == 1);  // GET+HEAD both map to GET
	assert(route0.methods.count(http::GET) == 1);
	assert(route0.root == "test/www");
	assert(route0.index == "index.html");
	assert(route0.directory_listing == false);
	
	// Route 1: upload
	const config::RouteConfig& route1 = server.routes[1];
	assert(route1.path == "/upload");
	assert(route1.methods.size() == 2);
	assert(route1.methods.count(http::POST) == 1);
	assert(route1.methods.count(http::DELETE) == 1);
	assert(route1.upload_dir == "test/uploads");
	assert(route1.max_body_size == 10485760);
	
	// Route 2: cgi
	const config::RouteConfig& route2 = server.routes[2];
	assert(route2.path == "/cgi-bin");
	assert(route2.cgi_enabled == true);
	assert(route2.cgi_handler == "/usr/bin/python3");
	assert(route2.cgi_extensions.size() == 1);  // cgi_extension (singular) in TOML
	assert(route2.cgi_extensions[0] == ".py");
	
	std::cout << "PASS" << std::endl;
}

static void test_minimal_config() {
	std::cout << "test_minimal_config... ";
	
	const char* minimal_toml = 
		"[server]\n"
		"port = 3000\n"
		"host = \"127.0.0.1\"\n";
	
	parser::InputStream stream(minimal_toml, std::strlen(minimal_toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	config::Document doc = result.value();
	
	config::GlobalConfig cfg = config::load_config(doc);
	
	assert(cfg.servers.size() == 1);
	assert(cfg.servers[0].listen[0] == "127.0.0.1:3000");
	
	std::cout << "PASS" << std::endl;
}

static void test_multiple_methods() {
	std::cout << "test_multiple_methods... ";
	
	const char* methods_toml = 
		"[server]\n"
		"port = 8080\n"
		"[[server.routes]]\n"
		"path = \"/api\"\n"
		"methods = [\"GET\", \"POST\", \"DELETE\"]\n";
	
	parser::InputStream stream(methods_toml, std::strlen(methods_toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	config::Document doc = result.value();
	
	config::GlobalConfig cfg = config::load_config(doc);
	
	assert(cfg.servers[0].routes.size() == 1);
	const config::RouteConfig& route = cfg.servers[0].routes[0];
	assert(route.methods.size() == 3);
	assert(route.methods.count(http::GET) == 1);
	assert(route.methods.count(http::POST) == 1);
	assert(route.methods.count(http::DELETE) == 1);
	
	std::cout << "PASS" << std::endl;
}

static void test_default_method() {
	std::cout << "test_default_method... ";
	
	const char* no_method_toml = 
		"[server]\n"
		"port = 8080\n"
		"[[server.routes]]\n"
		"path = \"/test\"\n";
	
	parser::InputStream stream(no_method_toml, std::strlen(no_method_toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	assert(result.is_valid());
	config::Document doc = result.value();
	
	config::GlobalConfig cfg = config::load_config(doc);
	
	const config::RouteConfig& route = cfg.servers[0].routes[0];
	assert(route.methods.size() == 1);
	assert(route.methods.count(http::GET) == 1);
	
	std::cout << "PASS" << std::endl;
}

int main() {
	try {
		test_load_example_config();
		test_minimal_config();
		test_multiple_methods();
		test_default_method();
		
		std::cout << "\nAll config tests passed!" << std::endl;
		return 0;
	} catch (const std::exception& e) {
		std::cerr << "\nTest failed: " << e.what() << std::endl;
		return 1;
	}
}
