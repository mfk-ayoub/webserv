#include "config/Parser.hpp"
#include "config/Document.hpp"
#include "config/Config.hpp"
#include "parser/InputStream.hpp"
#include <iostream>
#include <cstring>

int main() {
	const char* minimal_toml = 
		"[server]\n"
		"port = 3000\n"
		"host = \"127.0.0.1\"\n";
	
	parser::InputStream stream(minimal_toml, std::strlen(minimal_toml));
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(stream);
	
	if (!result.is_valid()) {
		std::cerr << "Parse failed" << std::endl;
		return 1;
	}
	
	config::Document doc = result.value();
	
	std::cout << "Keys:" << std::endl;
	std::vector<std::string> keys = doc.get_table_keys("");
	for (size_t i = 0; i < keys.size(); ++i) {
		std::cout << "  " << keys[i] << std::endl;
	}
	
	config::GlobalConfig cfg = config::load_config(doc);
	
	std::cout << "Root: " << cfg.servers[0].root << std::endl;
	
	return 0;
}
