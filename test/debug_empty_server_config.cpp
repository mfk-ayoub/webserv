#include "config/Parser.hpp"
#include "parser/InputStream.hpp"
#include <iostream>
#include <cstring>

int main() {
	const char* toml = "[server]\n";
	
	parser::InputStream stream(toml, std::strlen(toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	if (!result.is_valid()) {
		std::cerr << "Parse failed" << std::endl;
		return 1;
	}
	
	std::cout << "All keys:" << std::endl;
	std::vector<std::string> all_keys = result.value().get_table_keys("");
	for (size_t i = 0; i < all_keys.size(); ++i) {
		std::cout << "  " << all_keys[i] << std::endl;
	}
	
	std::cout << "\nServer keys:" << std::endl;
	std::vector<std::string> server_keys = result.value().get_table_keys("server");
	for (size_t i = 0; i < server_keys.size(); ++i) {
		std::cout << "  " << server_keys[i] << std::endl;
	}
	
	return 0;
}
