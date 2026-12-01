#include "config/Parser.hpp"
#include "config/Document.hpp"
#include "config/Config.hpp"
#include "parser/InputStream.hpp"
#include <iostream>
#include <fstream>
#include <sstream>

int main() {
	std::ifstream file("test/example.toml");
	std::ostringstream oss;
	oss << file.rdbuf();
	std::string content = oss.str();
	
	parser::InputStream stream(content.c_str(), content.size());
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	if (!result.is_valid()) {
		std::cerr << "Parse failed" << std::endl;
		return 1;
	}
	
	config::Document doc = result.value();
	config::GlobalConfig cfg = config::load_config(doc);
	
	std::cout << "Servers: " << cfg.servers.size() << std::endl;
	std::cout << "Routes: " << cfg.servers[0].routes.size() << std::endl;
	
	for (size_t i = 0; i < cfg.servers[0].routes.size(); ++i) {
		const config::RouteConfig& r = cfg.servers[0].routes[i];
		std::cout << "Route " << i << ": " << r.path << " methods=" << r.methods.size() << std::endl;
	}
	
	return 0;
}
