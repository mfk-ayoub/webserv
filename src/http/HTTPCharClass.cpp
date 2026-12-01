#include "http/HTTPCharClass.hpp"
#include <cstring>

namespace http {

HTTPCharClass::HTTPCharClass() : CharClass() {
	initialize_http_flags();
}

void HTTPCharClass::initialize_http_flags() {
	// RFC 2616 token characters: ALPHA / DIGIT / special
	// token = 1*<any CHAR except CTLs or separators>
	// separators = "(" | ")" | "<" | ">" | "@" | "," | ";" | ":" | "\" | <"> 
	//            | "/" | "[" | "]" | "?" | "=" | "{" | "}" | SP | HT
	
	const char* token_chars = 
		"!#$%&'*+-.0123456789"
		"ABCDEFGHIJKLMNOPQRSTUVWXYZ"
		"^_`abcdefghijklmnopqrstuvwxyz|~";
	
	for (const char* p = token_chars; *p; ++p) {
		set_flag(static_cast<unsigned char>(*p), HTTP_TOKEN);
	}
	
	// URI characters: unreserved = ALPHA / DIGIT / "-" / "." / "_" / "~"
	// + pct-encoded + sub-delims + ":" / "@" / "/" / "?"
	// Note: % is allowed for percent-encoding (RFC 3986 section 2.1)
	// We accept % but do NOT decode - raw URL passed to handlers
	const char* uri_chars =
		"-._~"  // unreserved (ALPHA/DIGIT already set)
		"!$&'()*+,;="  // sub-delims
		":@/?"  // gen-delims subset
		"%";    // percent-encoding marker  // gen-delims subset
	
	for (const char* p = uri_chars; *p; ++p) {
		set_flag(static_cast<unsigned char>(*p), URI_CHAR);
	}
	
	// ALPHA and DIGIT are also URI chars
	for (int c = 0; c < 256; ++c) {
		if (is_alpha(static_cast<char>(c)) || is_digit(static_cast<char>(c))) {
			set_flag(static_cast<unsigned char>(c), URI_CHAR);
		}
	}
}

bool HTTPCharClass::is_http_token(char c) const {
	return (table_[static_cast<unsigned char>(c)] & HTTP_TOKEN) != 0;
}

bool HTTPCharClass::is_uri_char(char c) const {
	return (table_[static_cast<unsigned char>(c)] & URI_CHAR) != 0;
}

bool HTTPCharClass::is_tchar(char c) const {
	// RFC 7230 tchar = "!" / "#" / "$" / "%" / "&" / "'" / "*" / "+" / "-" / 
	//                 "." / "0-9" / "A-Z" / "^" / "_" / "`" / "a-z" / "|" / "~"
	return is_http_token(c);
}

} // namespace http
