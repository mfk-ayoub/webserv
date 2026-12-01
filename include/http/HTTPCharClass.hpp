#ifndef HTTP_HTTPCHARCLASS_HPP
#define HTTP_HTTPCHARCLASS_HPP

#include "parser/CharClass.hpp"

namespace http {

// HTTP-specific character classification
// Extends base CharClass with HTTP token and URI characters
class HTTPCharClass : public parser::CharClass {
public:
	// Additional HTTP flags (bits 6-7 available)
	static const unsigned char HTTP_TOKEN = 1 << 6;  // RFC 2616 token chars
	static const unsigned char URI_CHAR   = 1 << 7;  // URI unreserved + pct-encoded

	HTTPCharClass();
	
	// HTTP-specific queries
	bool is_http_token(char c) const;
	bool is_uri_char(char c) const;
	bool is_tchar(char c) const;  // RFC 7230 tchar (token character)

private:
	void initialize_http_flags();
};

} // namespace http

#endif // HTTP_HTTPCHARCLASS_HPP
