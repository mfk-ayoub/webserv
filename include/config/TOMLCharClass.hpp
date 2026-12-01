#ifndef CONFIG_TOMLCHARCLASS_HPP
#define CONFIG_TOMLCHARCLASS_HPP

#include "parser/CharClass.hpp"

namespace config {

// TOML-specific character classification
class TOMLCharClass : public parser::CharClass {
public:
	// Additional TOML flags (bit 6 available)
	static const unsigned char TOML_BARE_KEY = 1 << 6;  // A-Za-z0-9_-

	TOMLCharClass();
	
	// TOML-specific queries
	bool is_bare_key_char(char c) const;

private:
	void initialize_toml_flags();
};

} // namespace config

#endif // CONFIG_TOMLCHARCLASS_HPP
