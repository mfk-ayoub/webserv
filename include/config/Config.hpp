#ifndef CONFIG_CONFIG_HPP
#define CONFIG_CONFIG_HPP

#include "config/Document.hpp"
#include "http/Request.hpp"
#include <string>
#include <vector>
#include <set>

namespace config {

/**
 * Route configuration for URL path mapping.
 * Corresponds to [[server.routes]] in TOML.
 */
struct RouteConfig {
	std::string path;                    // URL path prefix
	std::set<http::Method> methods;      // Allowed HTTP methods
	std::string root;                    // Document root override
	std::string index;                   // Index file (e.g., "index.html")
	bool directory_listing;              // Enable directory listing
	
	// Redirect
	std::string redirect_to;             // Redirect target URL
	int redirect_code;                   // 301 or 302
	
	// Upload
	std::string upload_dir;              // Upload directory path
	size_t max_body_size;                // Max request body size (bytes)
	
	// CGI
	bool cgi_enabled;                    // Enable CGI for this route
	std::string cgi_handler;             // CGI interpreter path
	std::string cgi_script;              // CGI script path
	std::vector<std::string> cgi_extensions; // CGI file extensions
	
	RouteConfig();
};

/**
 * Server block configuration.
 * Corresponds to [server] or [[server]] in TOML.
 */
struct ServerConfig {
	std::vector<std::string> listen;     // interface:port (e.g., "0.0.0.0:8080")
	std::string root;                    // Document root directory
	std::string index;                   // Default index file
	std::string error_pages;             // Error pages directory
	int timeout;                         // Timeout in seconds
	size_t max_body_size;                // Default max body size
	
	std::vector<RouteConfig> routes;     // Route configurations
	
	ServerConfig();
};

/**
 * Global configuration.
 */
struct GlobalConfig {
	size_t max_connections;              // Connection pool size
	std::vector<ServerConfig> servers;   // Server blocks
	
	GlobalConfig();
};

/**
 * Load configuration from TOML Document.
 * Validates paths via access() and converts to structured config.
 * @param doc Parsed TOML document
 * @return GlobalConfig or throws std::runtime_error on validation failure
 */
GlobalConfig load_config(const Document& doc);

} // namespace config

#endif // CONFIG_CONFIG_HPP
