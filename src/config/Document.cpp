#include "config/Document.hpp"
#include <algorithm>

namespace config {

Value Document::empty_value_;

Document::Document() : data_() {}

bool Document::has_key(const std::string& key) const {
	return data_.find(key) != data_.end();
}

const Value& Document::get(const std::string& key) const {
	std::map<std::string, Value>::const_iterator it = data_.find(key);
	if (it != data_.end()) {
		return it->second;
	}
	return empty_value_;
}

void Document::set(const std::string& key, const Value& value) {
	data_[key] = value;
}

std::vector<std::string> Document::get_table_keys(const std::string& prefix) const {
	std::vector<std::string> keys;
	
	// Handle empty prefix - return all keys
	if (prefix.empty()) {
		for (std::map<std::string, Value>::const_iterator it = data_.begin(); 
		     it != data_.end(); ++it) {
			keys.push_back(it->first);
		}
		return keys;
	}
	
	// Optimization: Use lower_bound to jump to first potential match
	std::string search_prefix = prefix + ".";
	std::map<std::string, Value>::const_iterator it = data_.lower_bound(search_prefix);
	
	// Iterate only while prefix matches
	for (; it != data_.end(); ++it) {
		if (it->first.compare(0, search_prefix.size(), search_prefix) != 0) {
			break;
		}
		keys.push_back(it->first);
	}
	
	return keys;
}

} // namespace config
