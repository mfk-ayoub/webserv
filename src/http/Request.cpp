#include "http/Request.hpp"
#include <algorithm>
#include <cctype>

namespace http {

Request::Request() : method(UNKNOWN_METHOD), path(), version(), headers(), body() {}

bool Request::has_header(const std::string& name) const {
	// Headers are stored lowercase, so just lowercase search term
	std::string lower_name = name;
	for (size_t i = 0; i < lower_name.size(); ++i) {
		lower_name[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(lower_name[i])));
	}
	// O(log N) map lookup
	return headers.find(lower_name) != headers.end();
}

std::string Request::get_header(const std::string& name) const {
	// Headers are stored lowercase, so just lowercase search term
	std::string lower_name = name;
	for (size_t i = 0; i < lower_name.size(); ++i) {
		lower_name[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(lower_name[i])));
	}
	// O(log N) map lookup
	std::map<std::string, std::string>::const_iterator it = headers.find(lower_name);
	if (it != headers.end()) {
		return it->second;
	}
	return "";
}

} // namespace http
