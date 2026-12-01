#ifndef PARSER_CHARCLASS_HPP
#define PARSER_CHARCLASS_HPP

namespace parser {

/**
 * Character classification using lookup table with bitwise flags.
 * Base class provides common character classes, designed for inheritance
 * to add domain-specific flags without modifying base.
 * 
 * CRITICAL: Table is per-instance to prevent collision between HTTP and TOML parsers.
 */
class CharClass {
public:
	// Character class flags (bitwise)
	enum Flags {
		DIGIT       = 1 << 0,  // 0-9
		ALPHA_LOWER = 1 << 1,  // a-z
		ALPHA_UPPER = 1 << 2,  // A-Z
		SPACE       = 1 << 3,  // space, tab, CR, LF
		HEX         = 1 << 4   // 0-9, a-f, A-F
	};

	CharClass();
	virtual ~CharClass();

	// Query methods (non-static, use instance table)
	bool is_digit(char c) const;
	bool is_alpha(char c) const;
	bool is_upper(char c) const;
	bool is_lower(char c) const;
	bool is_space(char c) const;
	bool is_hex(char c) const;
	bool is_alnum(char c) const;

protected:
	// Instance lookup table (256 bytes per instance, prevents parser collision)
	unsigned char table_[256];
	
	void initialize();
	void set_flag(unsigned char c, unsigned char flag);
};

} // namespace parser

#endif // PARSER_CHARCLASS_HPP
