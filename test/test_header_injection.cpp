#include "http/Parser.hpp"
#include "parser/InputStream.hpp"
#include "parser/ParseResult.hpp"
#include <iostream>
#include <cassert>
#include <cstring>
#include <string>

// Forward declarations
static void test_crlf_injection();
static void test_multiple_content_length();
static void test_null_byte_in_header();
static void test_oversized_header();
static void test_header_line_folding();
static void test_empty_header_name();
static void test_header_name_with_spaces();

// Test 1: Newline injection in header value (LF without CR)
static void test_crlf_injection() {
	std::cout << "Test 1: Newline injection in header value... ";
	
	// Attempt to inject with bare LF (without CR)
	// This tests if parser validates against \n within the value
	// Note: consume_until('\r') naturally protects against \r, but \n is different
	char malicious_request[] = 
		"GET /test HTTP/1.0\r\n"
		"Host: example.com\r\n"
		"User-Agent: Evil";  // Will insert \n here
	const size_t injection_pos = std::strlen(malicious_request);
	std::string request_str(malicious_request, injection_pos);
	request_str += '\n';  // Bare LF injection
	request_str += "X-Injected: malicious\r\n\r\n";
	
	parser::InputStream input(request_str.c_str(), request_str.size());
	http::Parser parser;
	
	parser::ParseResult<http::Request> result = parser.parse(input);
	
	// Should reject bare LF in header value
	assert(result.is_invalid());
	
	std::cout << "PASS" << std::endl;
}

// Test 2: Multiple Content-Length headers (request smuggling)
static void test_multiple_content_length() {
	std::cout << "Test 2: Multiple Content-Length headers... ";
	
	const char* malicious_request = 
		"POST /upload HTTP/1.1\r\n"
		"Host: example.com\r\n"
		"Content-Length: 10\r\n"
		"Content-Length: 5\r\n"  // Duplicate - should be rejected
		"\r\n"
		"test=data";
	
	parser::InputStream input(malicious_request, std::strlen(malicious_request));
	http::Parser parser;
	
	parser::ParseResult<http::Request> result = parser.parse(input);
	
	// Should reject duplicate Content-Length
	assert(result.is_invalid());
	
	std::cout << "PASS" << std::endl;
}

// Test 3: Null byte in header value
static void test_null_byte_in_header() {
	std::cout << "Test 3: Null byte in header value... ";
	
	// Create request with embedded null byte in header value
	std::string request_str = 
		"GET /test HTTP/1.0\r\n"
		"Host: example.com\r\n"
		"X-Custom: value";
	request_str += '\0';  // Embed null byte
	request_str += "injected\r\n\r\n";
	
	parser::InputStream input(request_str.c_str(), request_str.size());
	http::Parser parser;
	
	parser::ParseResult<http::Request> result = parser.parse(input);
	
	// Should reject null byte in header value
	assert(result.is_invalid());
	
	std::cout << "PASS" << std::endl;
}

// Test 4: Oversized header (DoS protection)
static void test_oversized_header() {
	std::cout << "Test 4: Oversized header... ";
	
	// Create request with very large header value (> 16KB)
	std::string large_value(20000, 'A');  // 20KB of 'A'
	std::string malicious_request = 
		"GET /test HTTP/1.0\r\n"
		"Host: example.com\r\n"
		"X-Large: " + large_value + "\r\n"
		"\r\n";
	
	parser::InputStream input(malicious_request.c_str(), malicious_request.size());
	http::Parser parser;
	
	parser::ParseResult<http::Request> result = parser.parse(input);
	
	// Should reject oversized header
	assert(result.is_invalid());
	
	std::cout << "PASS" << std::endl;
}

// Test 5: Header line folding (obsolete in HTTP/1.1)
static void test_header_line_folding() {
	std::cout << "Test 5: Header line folding... ";
	
	const char* malicious_request = 
		"GET /test HTTP/1.1\r\n"
		"Host: example.com\r\n"
		"X-Folded: first line\r\n"
		" continuation\r\n"  // Line folding with leading space
		"\r\n";
	
	parser::InputStream input(malicious_request, std::strlen(malicious_request));
	http::Parser parser;
	
	parser::ParseResult<http::Request> result = parser.parse(input);
	
	// Should reject line folding (deprecated in HTTP/1.1, removed in HTTP/2)
	assert(result.is_invalid());
	
	std::cout << "PASS" << std::endl;
}

// Test 6: Empty header name
static void test_empty_header_name() {
	std::cout << "Test 6: Empty header name... ";
	
	const char* malicious_request = 
		"GET /test HTTP/1.0\r\n"
		"Host: example.com\r\n"
		": value\r\n"  // Empty header name
		"\r\n";
	
	parser::InputStream input(malicious_request, std::strlen(malicious_request));
	http::Parser parser;
	
	parser::ParseResult<http::Request> result = parser.parse(input);
	
	// Should reject empty header name
	assert(result.is_invalid());
	
	std::cout << "PASS" << std::endl;
}

// Test 7: Header name with spaces
static void test_header_name_with_spaces() {
	std::cout << "Test 7: Header name with spaces... ";
	
	const char* malicious_request = 
		"GET /test HTTP/1.0\r\n"
		"Host: example.com\r\n"
		"Bad Header: value\r\n"  // Space in header name
		"\r\n";
	
	parser::InputStream input(malicious_request, std::strlen(malicious_request));
	http::Parser parser;
	
	parser::ParseResult<http::Request> result = parser.parse(input);
	
	// Should reject space in header name
	assert(result.is_invalid());
	
	std::cout << "PASS" << std::endl;
}

int main() {
	std::cout << "=== HTTP Header Injection Tests ===" << std::endl;
	
	test_crlf_injection();
	test_multiple_content_length();
	test_null_byte_in_header();
	test_oversized_header();
	test_header_line_folding();
	test_empty_header_name();
	test_header_name_with_spaces();
	
	std::cout << "\n✓ ALL TESTS PASSED" << std::endl;
	return 0;
}
