#include "http/Response.hpp"
#include <sstream>
#include <cstdio>

namespace http {

Response::Response()
	: status_code_(200)
	, reason_phrase_("OK") {
	// Set default headers
	set_header("Server", "webserv/1.0");
	set_header("Connection", "close");
}

Response::~Response() {}

void Response::set_status(int code) {
	status_code_ = code;
	reason_phrase_ = default_reason(code);
}

void Response::set_status(int code, const std::string& reason) {
	status_code_ = code;
	reason_phrase_ = reason;
}

void Response::set_header(const std::string& name, const std::string& value) {
	headers_[name] = value;
}

std::string Response::get_header(const std::string& name) const {
	std::map<std::string, std::string>::const_iterator it = headers_.find(name);
	if (it != headers_.end()) {
		return it->second;
	}
	return "";
}

bool Response::has_header(const std::string& name) const {
	return headers_.find(name) != headers_.end();
}

void Response::set_content_type(const std::string& mime_type) {
	set_header("Content-Type", mime_type);
}

void Response::set_content_length(size_t length) {
	char buf[32];
	std::sprintf(buf, "%zu", length);
	set_header("Content-Length", buf);
}

void Response::set_body(const std::string& content) {
	body_ = content;
	set_content_length(body_.size());
}

void Response::append_body(const char* data, size_t len) {
	body_.append(data, len);
	set_content_length(body_.size());
}

std::string Response::serialize() const {
	std::ostringstream oss;
	
	// Status line: HTTP/1.0 200 OK\r\n
	oss << "HTTP/1.0 " << status_code_ << " " << reason_phrase_ << "\r\n";
	
	// Headers
	for (std::map<std::string, std::string>::const_iterator it = headers_.begin();
	     it != headers_.end(); ++it) {
		oss << it->first << ": " << it->second << "\r\n";
	}
	
	// Empty line separating headers from body
	oss << "\r\n";
	
	// Body
	oss << body_;
	
	return oss.str();
}

std::string Response::serialize_head() const {
	std::ostringstream oss;
	
	// Status line: HTTP/1.0 200 OK\r\n
	oss << "HTTP/1.0 " << status_code_ << " " << reason_phrase_ << "\r\n";
	
	// Headers (including Content-Length for the body that would be sent)
	for (std::map<std::string, std::string>::const_iterator it = headers_.begin();
	     it != headers_.end(); ++it) {
		oss << it->first << ": " << it->second << "\r\n";
	}
	
	// Empty line - no body for HEAD
	oss << "\r\n";
	
	return oss.str();
}

Response Response::error(int code, const std::string& message) {
	Response resp;
	resp.set_status(code);
	resp.set_content_type("text/html");
	
	// Simple HTML error page
	std::ostringstream body;
	body << "<html><head><title>" << code << " " << resp.reason_phrase()
	     << "</title></head><body><h1>" << code << " " << resp.reason_phrase()
	     << "</h1><p>" << message << "</p><hr><p>webserv/1.0</p></body></html>";
	
	resp.set_body(body.str());
	return resp;
}

const char* Response::default_reason(int code) {
	switch (code) {
		case 200: return "OK";
		case 201: return "Created";
		case 204: return "No Content";
		case 301: return "Moved Permanently";
		case 302: return "Found";
		case 304: return "Not Modified";
		case 400: return "Bad Request";
		case 403: return "Forbidden";
		case 404: return "Not Found";
		case 405: return "Method Not Allowed";
		case 408: return "Request Timeout";
		case 409: return "Conflict";
		case 411: return "Length Required";
		case 413: return "Payload Too Large";
		case 415: return "Unsupported Media Type";
		case 431: return "Request Header Fields Too Large";
		case 500: return "Internal Server Error";
		case 501: return "Not Implemented";
		case 502: return "Bad Gateway";
		case 503: return "Service Unavailable";
		case 504: return "Gateway Timeout";
		case 507: return "Insufficient Storage";
		default: return "Unknown";
	}
}

} // namespace http
