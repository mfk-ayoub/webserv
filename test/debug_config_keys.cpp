#include "config/Parser.hpp"
#include "parser/InputStream.hpp"
#include <iostream>
#include <cstring>

int main() {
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
	
	if (!result.is_valid()) {
		std::cerr << "Parse failed" << std::endl;
		return 1;
	}
	
	std::cout << "All keys:" << std::endl;
	std::vector<std::string> all_keys = result.value().get_table_keys("");
	for (std::size_t i = 0; i < all_keys.size(); ++i) {
		std::cout << "  " << all_keys[i] << std::endl;
	}
	
	std::cout << "\nServer keys:" << std::endl;
	std::vector<std::string> server_keys = result.value().get_table_keys("server");
	for (std::size_t i = 0; i < server_keys.size(); ++i) {
		std::cout << "  " << server_keys[i] << std::endl;
	}
	
	return 0;
}
