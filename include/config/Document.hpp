#ifndef CONFIG_DOCUMENT_HPP
#define CONFIG_DOCUMENT_HPP

#include <string>
#include <vector>
#include <map>

namespace config {

// TOML value types
enum ValueType {
	VALUE_STRING,
	VALUE_INTEGER,
	VALUE_BOOLEAN,
	VALUE_ARRAY,
	VALUE_TABLE
};

// Generic TOML value
struct Value {
	ValueType type;
	std::string str_value;
	int int_value;
	bool bool_value;
	std::vector<Value> array_value;
	std::map<std::string, Value> table_value;
	
	Value() : type(VALUE_STRING), str_value(), int_value(0), bool_value(false) {}
};

// Parsed TOML document structure
// Tables stored in flat map with dotted keys: "server.routes.0.path"
class Document {
public:
	Document();
	
	// Access values
	bool has_key(const std::string& key) const;
	const Value& get(const std::string& key) const;
	
	// Modification (used by parser)
	void set(const std::string& key, const Value& value);
	
	// Table navigation
	std::vector<std::string> get_table_keys(const std::string& prefix) const;

private:
	std::map<std::string, Value> data_;
	static Value empty_value_;
};

} // namespace config

#endif // CONFIG_DOCUMENT_HPP
