#include "parser/CharClass.hpp"
#include <cstring>

namespace parser {

CharClass::CharClass() {
	// Zero-initialize table
	std::memset(table_, 0, sizeof(table_));
	initialize();
}

CharClass::~CharClass() {}

void CharClass::initialize() {
	// Digits 0-9
	for (unsigned char c = '0'; c <= '9'; ++c) {
		set_flag(c, DIGIT | HEX);
	}
	
	// Lowercase a-z
	for (unsigned char c = 'a'; c <= 'z'; ++c) {
		set_flag(c, ALPHA_LOWER);
	}
	
	// Uppercase A-Z
	for (unsigned char c = 'A'; c <= 'Z'; ++c) {
		set_flag(c, ALPHA_UPPER);
	}
	
	// Hex a-f, A-F
	for (unsigned char c = 'a'; c <= 'f'; ++c) {
		set_flag(c, HEX);
	}
	for (unsigned char c = 'A'; c <= 'F'; ++c) {
		set_flag(c, HEX);
	}
	
	// Whitespace
	set_flag(' ', SPACE);
	set_flag('\t', SPACE);
	set_flag('\r', SPACE);
	set_flag('\n', SPACE);
}

void CharClass::set_flag(unsigned char c, unsigned char flag) {
	table_[c] |= flag;
}

bool CharClass::is_digit(char c) const {
	return (table_[static_cast<unsigned char>(c)] & DIGIT) != 0;
}

bool CharClass::is_alpha(char c) const {
	return (table_[static_cast<unsigned char>(c)] & (ALPHA_LOWER | ALPHA_UPPER)) != 0;
}

bool CharClass::is_upper(char c) const {
	return (table_[static_cast<unsigned char>(c)] & ALPHA_UPPER) != 0;
}

bool CharClass::is_lower(char c) const {
	return (table_[static_cast<unsigned char>(c)] & ALPHA_LOWER) != 0;
}

bool CharClass::is_space(char c) const {
	return (table_[static_cast<unsigned char>(c)] & SPACE) != 0;
}

bool CharClass::is_hex(char c) const {
	return (table_[static_cast<unsigned char>(c)] & HEX) != 0;
}

bool CharClass::is_alnum(char c) const {
	return (table_[static_cast<unsigned char>(c)] & (DIGIT | ALPHA_LOWER | ALPHA_UPPER)) != 0;
}

} // namespace parser
