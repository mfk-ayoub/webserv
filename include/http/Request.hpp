#ifndef HTTP_REQUEST_HPP
#define HTTP_REQUEST_HPP

#include "parser/StringView.hpp"
#include <string>
#include <map>

namespace http {

enum Method {
	GET,
	HEAD,
	POST,
	DELETE,
	UNKNOWN_METHOD
};

struct Request {
	Method method;
	parser::StringView path;
	parser::StringView version;
	std::map<std::string, std::string> headers;
	std::string body;
	
	Request();
	
	// Helper to get header value
	bool has_header(const std::string& name) const;
	std::string get_header(const std::string& name) const;
};

} // namespace http

#endif // HTTP_REQUEST_HPP
