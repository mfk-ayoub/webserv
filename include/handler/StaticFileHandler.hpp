#ifndef HANDLER_STATIC_FILE_HANDLER_HPP
#define HANDLER_STATIC_FILE_HANDLER_HPP

#include "handler/Handler.hpp"
#include "config/Config.hpp"
#include <string>

namespace server {
	class Connection;
}

namespace handler {

/**
 * Static file serving handler (Step 14).
 * 
 * Serves files from configured document root with:
 * - Path normalization (. and .. collapse)
 * - Security validation (prevent directory escape)
 * - Index file serving for directories
 * - Content-Type detection from extension
 * - Small file buffering (<64KB)
 * - Large file streaming (>=64KB)
 * 
 * Regular disk files exempt from epoll (synchronous read permitted).
 */
class StaticFileHandler : public Handler {
public:
	StaticFileHandler();
	~StaticFileHandler();
	
	// Handler interface
	bool process(const http::Request& request, const config::RouteConfig& route,
	             http::Response& response, server::Connection& connection);
	
private:
	// Path security and normalization
	std::string normalize_path(const std::string& path) const;
	bool is_safe_path(const std::string& normalized, const std::string& root) const;
	
	// File operations
	bool file_exists(const std::string& path) const;
	bool is_readable(const std::string& path) const;
	bool is_directory(const std::string& path) const;
	size_t get_file_size(const std::string& path) const;
	
	// Content-Type detection
	std::string get_content_type(const std::string& path) const;
	
	// File serving modes
	void serve_small_file(const std::string& path, http::Response& response) const;
	void serve_large_file(const std::string& path, size_t file_size,
	                      http::Response& response, server::Connection& connection) const;
	
	// Directory listing (Step 22)
	void serve_directory_listing(const std::string& dir_path, const std::string& request_path,
	                             http::Response& response) const;
};

} // namespace handler

#endif // HANDLER_STATIC_FILE_HANDLER_HPP
