#ifndef HTTP_RESPONSE_HPP
#define HTTP_RESPONSE_HPP

#include <string>
#include <map>

namespace http {

/**
 * HTTP response model.
 * Represents an HTTP/1.0 response with status, headers, and body.
 */
class Response {
public:
	Response();
	~Response();
	
	// Status manipulation
	void set_status(int code);
	void set_status(int code, const std::string& reason);
	int status_code() const { return status_code_; }
	const std::string& reason_phrase() const { return reason_phrase_; }
	
	// Header manipulation
	void set_header(const std::string& name, const std::string& value);
	std::string get_header(const std::string& name) const;
	bool has_header(const std::string& name) const;
	void set_content_type(const std::string& mime_type);
	void set_content_length(size_t length);
	
	// Body manipulation
	void set_body(const std::string& content);
	void append_body(const char* data, size_t len);
	const std::string& body() const { return body_; }
	
	// Serialization to HTTP/1.0 format
	// Returns complete response string: "HTTP/1.0 200 OK\r\n..."
	std::string serialize() const;
	
	// Serialize headers only (for HEAD requests)
	// Returns status line + headers without body
	std::string serialize_head() const;
	
	// Helper: build error response
	static Response error(int code, const std::string& message);
	
private:
	int status_code_;
	std::string reason_phrase_;
	std::map<std::string, std::string> headers_;
	std::string body_;
	
	// Helper: get reason phrase for status code
	static const char* default_reason(int code);
};

} // namespace http

#endif // HTTP_RESPONSE_HPP
