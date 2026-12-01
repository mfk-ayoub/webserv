#include "config/TOMLCharClass.hpp"

namespace config {

TOMLCharClass::TOMLCharClass() : CharClass() {
	initialize_toml_flags();
}

void TOMLCharClass::initialize_toml_flags() {
	// TOML bare keys: A-Z a-z 0-9 _ -
	// (ALPHA and DIGIT already set by base CharClass)
	
	for (int c = 0; c < 256; ++c) {
		if (is_alpha(static_cast<char>(c)) || 
		    is_digit(static_cast<char>(c)) ||
		    c == '_' || c == '-') {
			set_flag(static_cast<unsigned char>(c), TOML_BARE_KEY);
		}
	}
}

bool TOMLCharClass::is_bare_key_char(char c) const {
	return (table_[static_cast<unsigned char>(c)] & TOML_BARE_KEY) != 0;
}

} // namespace config
