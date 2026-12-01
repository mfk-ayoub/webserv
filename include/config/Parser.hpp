#ifndef CONFIG_PARSER_HPP
#define CONFIG_PARSER_HPP

#include "config/Document.hpp"
#include "config/TOMLCharClass.hpp"
#include "parser/Lexer.hpp"
#include "parser/InputStream.hpp"
#include "parser/ParseResult.hpp"
#include <vector>
#include <map>

namespace config {

// TOML parser - PDA (FSM + explicit stack for nesting)
class Parser {
public:
	Parser();
	
	// Parse TOML document
	parser::ParseResult<Document> parse(parser::InputStream& stream);

private:
	TOMLCharClass char_class_;
	Document document_;
	std::vector<std::string> table_path_;  // Stack for nested tables
	std::map<std::string, int> array_table_counts_;  // Track array-of-tables indices
	std::string current_parent_prefix_;  // Indexed prefix for nested array-of-tables
	std::size_t line_number_;
	
	// Parsing methods
	parser::ParseResult<bool> parse_document(parser::Lexer& lexer);
	parser::ParseResult<bool> resolve_line(parser::Lexer& lexer);
	parser::ParseResult<bool> resolve_table_header(parser::Lexer& lexer);
	parser::ParseResult<bool> resolve_array_table_header(parser::Lexer& lexer);
	parser::ParseResult<bool> resolve_key_value(parser::Lexer& lexer);
	
	// Value parsing
	parser::ParseResult<Value> resolve_value(parser::Lexer& lexer);
	parser::ParseResult<Value> resolve_string(parser::Lexer& lexer);
	parser::ParseResult<Value> resolve_integer(parser::Lexer& lexer);
	parser::ParseResult<Value> resolve_boolean(parser::Lexer& lexer);
	parser::ParseResult<Value> resolve_array(parser::Lexer& lexer);
	
	// Key parsing
	parser::ParseResult<std::string> resolve_key(parser::Lexer& lexer);
	parser::ParseResult<std::string> resolve_dotted_key(parser::Lexer& lexer);
	
	// Helpers
	void skip_whitespace_and_comments(parser::Lexer& lexer);
	std::string build_full_key(const std::string& key) const;
	bool is_newline(char c) const;
};

} // namespace config

#endif // CONFIG_PARSER_HPP
