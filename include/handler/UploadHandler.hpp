#ifndef HANDLER_UPLOAD_HANDLER_HPP
#define HANDLER_UPLOAD_HANDLER_HPP

#include "handler/Handler.hpp"
#include "config/Config.hpp"
#include <string>
#include <stdint.h>

namespace handler {

/**
 * Upload handler for file uploads via POST (Step 15).
 * 
 * Features:
 * - POST method validation (405 if not POST)
 * - Content-Length requirement (411 if missing)
 * - Size validation against max_body_size (413 if exceeded)
 * - Multipart delegation to CGI (415 if no CGI)
 * - Filename extraction from URI or generation
 * - Synchronous disk write (regular files exempt from epoll)
 * - Security: path sanitization, no overwrites (409)
 * 
 * Filename strategy (HTTP/1.0):
 * 1. Extract from URI: POST /upload/file.txt → file.txt
 * 2. Generate if missing: upload_<random>.bin
 */
class UploadHandler : public Handler {
public:
	UploadHandler();
	~UploadHandler();
	
	// Handler interface
	bool process(const http::Request& request, const config::RouteConfig& route,
	             http::Response& response, server::Connection& connection);
	
private:
	// Filename extraction and generation
	std::string extract_filename(const std::string& path, const std::string& route_prefix) const;
	std::string generate_filename() const;
	std::string sanitize_filename(const std::string& filename) const;
	
	// Path security
	bool is_safe_filename(const std::string& filename) const;
	
	// File operations
	bool write_upload(const std::string& full_path, const std::string& body,
	                  http::Response& response) const;
};

} // namespace handler

#endif // HANDLER_UPLOAD_HANDLER_HPP
