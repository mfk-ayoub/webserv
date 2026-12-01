#include "config/Config.hpp"
#include <sstream>
#include <stdexcept>
#include <unistd.h>
#include <cstdlib>

namespace config {

RouteConfig::RouteConfig()
	: path("/")
	, methods()
	, root()       // empty = inherit from server
	, index()      // empty = inherit from server
	, directory_listing(false)
	, redirect_to()
	, redirect_code(0)
	, upload_dir()
	, max_body_size(0)  // 0 = inherit from server
	, cgi_enabled(false)
	, cgi_handler()
	, cgi_script()
	, cgi_extensions() {}

ServerConfig::ServerConfig()
	: listen()
	, root(".")  // Default to current directory
	, index("index.html")
	, error_pages()
	, timeout(30)
	, max_body_size(1048576)
	, routes() {}

GlobalConfig::GlobalConfig()
	: max_connections(1024)
	, servers() {}

// Helper: Type-safe integer extraction
static int get_integer(const Document& doc, const std::string& key, const std::string& context) {
	if (!doc.has_key(key)) {
		throw std::runtime_error(context + ": key '" + key + "' not found");
	}
	const Value& val = doc.get(key);
	if (val.type != VALUE_INTEGER) {
		std::ostringstream oss;
		oss << context << ": expected integer for '" << key << "', got ";
		if (val.type == VALUE_STRING) oss << "string '" << val.str_value << "'";
		else if (val.type == VALUE_BOOLEAN) oss << "boolean";
		else oss << "non-integer type";
		throw std::runtime_error(oss.str());
	}
	return val.int_value;
}

// Helper: Type-safe string extraction
static std::string get_string(const Document& doc, const std::string& key, const std::string& context) {
	if (!doc.has_key(key)) {
		throw std::runtime_error(context + ": key '" + key + "' not found");
	}
	const Value& val = doc.get(key);
	if (val.type != VALUE_STRING) {
		throw std::runtime_error(context + ": expected string for '" + key + "'");
	}
	return val.str_value;
}

// Helper: Count array elements using get_table_keys (handles gaps correctly)
// TOML [[table]] syntax creates keys like "prefix.0.field", "prefix.1.field", etc.
// This parses all keys to find distinct numeric indices, handling gaps and out-of-order
static size_t count_array_elements(const Document& doc, const std::string& prefix) {
	std::vector<std::string> keys = doc.get_table_keys(prefix);
	std::set<size_t> indices;
	
	// Parse all keys to extract numeric indices
	std::string prefix_dot = prefix + ".";
	for (size_t i = 0; i < keys.size(); ++i) {
		const std::string& key = keys[i];
		
		// Skip if doesn't start with prefix
		if (key.compare(0, prefix_dot.size(), prefix_dot) != 0) {
			continue;
		}
		
		// Extract part after prefix: "server.routes.0.path" -> "0.path"
		std::string suffix = key.substr(prefix_dot.size());
		
		// Find first dot to isolate index: "0.path" -> "0"
		size_t dot_pos = suffix.find('.');
		std::string index_str = (dot_pos != std::string::npos) 
		                        ? suffix.substr(0, dot_pos) 
		                        : suffix;
		
		// Parse index (manual atoi since strtol not in C++98)
		size_t index = 0;
		bool valid = true;
		for (size_t j = 0; j < index_str.size(); ++j) {
			if (index_str[j] < '0' || index_str[j] > '9') {
				valid = false;
				break;
			}
			index = index * 10 + static_cast<size_t>(index_str[j] - '0');
		}
		
		if (valid && !index_str.empty()) {
			indices.insert(index);
		}
	}
	
	// Validate no gaps: indices should be [0, 1, 2, ..., n-1]
	if (!indices.empty()) {
		size_t max_index = *indices.rbegin();
		if (indices.size() != max_index + 1) {
			// Gap detected
			throw std::runtime_error("Array indices have gaps (e.g., missing " + prefix + ".N)");
		}
	}
	
	return indices.size();
}

// Helper: Parse HTTP methods from array
static std::set<http::Method> parse_methods(const Value& methods_array) {
	std::set<http::Method> methods;
	
	if (methods_array.type != VALUE_ARRAY) {
		return methods;
	}
	
	for (size_t i = 0; i < methods_array.array_value.size(); ++i) {
		const Value& method_val = methods_array.array_value[i];
		if (method_val.type != VALUE_STRING) {
			continue;
		}
		
		if (method_val.str_value == "GET") {
			methods.insert(http::GET);
		} else if (method_val.str_value == "POST") {
			methods.insert(http::POST);
		} else if (method_val.str_value == "DELETE") {
			methods.insert(http::DELETE);
		}
		// HEAD and other methods not supported - parser will reject with 501
	}
	
	return methods;
}

// Helper: Parse string array
static std::vector<std::string> parse_string_array(const Value& array_val) {
	std::vector<std::string> result;
	
	if (array_val.type != VALUE_ARRAY) {
		return result;
	}
	
	for (size_t i = 0; i < array_val.array_value.size(); ++i) {
		const Value& str_val = array_val.array_value[i];
		if (str_val.type == VALUE_STRING) {
			result.push_back(str_val.str_value);
		}
	}
	
	return result;
}

// Helper: Validate path exists and is accessible
static void validate_path(const std::string& path, const std::string& context) {
	if (path.empty()) {
		return;  // Empty paths are optional
	}
	
	if (access(path.c_str(), F_OK) != 0) {
		std::ostringstream oss;
		oss << context << ": path '" << path << "' does not exist";
		throw std::runtime_error(oss.str());
	}
}

// Load RouteConfig from Document
static RouteConfig load_route(const Document& doc, const std::string& prefix) {
	RouteConfig route;
	
	// Required: path
	if (doc.has_key(prefix + ".path")) {
		route.path = doc.get(prefix + ".path").str_value;
	}
	
	// Methods
	if (doc.has_key(prefix + ".methods")) {
		route.methods = parse_methods(doc.get(prefix + ".methods"));
	}
	if (route.methods.empty()) {
		route.methods.insert(http::GET);  // Default to GET
	}
	
	// Root override
	if (doc.has_key(prefix + ".root")) {
		route.root = doc.get(prefix + ".root").str_value;
	}
	
	// Index
	// Sentinel "." means "explicitly disabled" (force autoindex)
	// Empty "" means "inherit from server"
	if (doc.has_key(prefix + ".index")) {
		const Value& index_val = doc.get(prefix + ".index");
		if (index_val.type == VALUE_STRING) {
			route.index = index_val.str_value.empty() ? "." : index_val.str_value;
		} else if (index_val.type == VALUE_ARRAY && !index_val.array_value.empty()) {
			const std::string& first = index_val.array_value[0].str_value;
			route.index = first.empty() ? "." : first;
		}
	}
	
	// Directory listing (autoindex takes precedence, NGINX style)
	if (doc.has_key(prefix + ".autoindex")) {
		route.directory_listing = doc.get(prefix + ".autoindex").bool_value;
	} else if (doc.has_key(prefix + ".directory_listing")) {
		route.directory_listing = doc.get(prefix + ".directory_listing").bool_value;
	}
	
	// Redirect - support both "redirect_to" and "return" syntax
	if (doc.has_key(prefix + ".redirect_to")) {
		route.redirect_to = doc.get(prefix + ".redirect_to").str_value;
		route.redirect_code = 301;  // Default
	}
	if (doc.has_key(prefix + ".redirect_code")) {
		route.redirect_code = doc.get(prefix + ".redirect_code").int_value;
	}
	// Support nginx-style "return = 301 /path" syntax
	if (doc.has_key(prefix + ".return")) {
		std::string ret = doc.get(prefix + ".return").str_value;
		// Parse "CODE URL" format
		size_t space_pos = ret.find(' ');
		if (space_pos != std::string::npos) {
			std::string code_str = ret.substr(0, space_pos);
			std::string url = ret.substr(space_pos + 1);
			route.redirect_code = std::atoi(code_str.c_str());
			route.redirect_to = url;
		}
	}
	
	// Upload (upload_dir takes precedence, upload_path is alias)
	if (doc.has_key(prefix + ".upload_dir")) {
		route.upload_dir = get_string(doc, prefix + ".upload_dir", "route.upload_dir");
	} else if (doc.has_key(prefix + ".upload_path")) {
		route.upload_dir = get_string(doc, prefix + ".upload_path", "route.upload_path");
	}
	if (doc.has_key(prefix + ".max_body_size")) {
		int size_val = get_integer(doc, prefix + ".max_body_size", "route.max_body_size");
		if (size_val < 0) {
			throw std::runtime_error("route.max_body_size cannot be negative");
		}
		route.max_body_size = static_cast<size_t>(size_val);
	}
	
	// CGI
	if (doc.has_key(prefix + ".cgi_enabled")) {
		route.cgi_enabled = doc.get(prefix + ".cgi_enabled").bool_value;
	}
	// CGI handler path (cgi_path takes precedence)
	if (doc.has_key(prefix + ".cgi_path")) {
		route.cgi_enabled = true;
		route.cgi_handler = doc.get(prefix + ".cgi_path").str_value;
	} else if (doc.has_key(prefix + ".cgi_handler")) {
		route.cgi_enabled = true;
		route.cgi_handler = doc.get(prefix + ".cgi_handler").str_value;
	}
	if (doc.has_key(prefix + ".cgi_script")) {
		route.cgi_script = doc.get(prefix + ".cgi_script").str_value;
	}
	// CGI extensions (array takes precedence over singular)
	if (doc.has_key(prefix + ".cgi_extensions")) {
		route.cgi_extensions = parse_string_array(doc.get(prefix + ".cgi_extensions"));
	} else if (doc.has_key(prefix + ".cgi_extension")) {
		route.cgi_extensions.push_back(doc.get(prefix + ".cgi_extension").str_value);
	}
	
	return route;
}

// Load ServerConfig from Document
static ServerConfig load_server(const Document& doc, const std::string& prefix) {
	ServerConfig server;
	
	// Listen addresses (synthesize from port/host if needed)
	if (doc.has_key(prefix + ".listen")) {
		const Value& listen_val = doc.get(prefix + ".listen");
		
		// Handle both string and array
		if (listen_val.type == VALUE_STRING) {
			// Single listen address as string
			server.listen.push_back(listen_val.str_value);
		} else if (listen_val.type == VALUE_ARRAY) {
			// Multiple listen addresses as array
			server.listen = parse_string_array(listen_val);
		}
	} else {
		// Fallback: construct from port + host
		std::string host = "0.0.0.0";
		int port = 8080;
		
		if (doc.has_key(prefix + ".host")) {
			host = get_string(doc, prefix + ".host", "server.host");
		}
		if (doc.has_key(prefix + ".port")) {
			port = get_integer(doc, prefix + ".port", "server.port");
			if (port < 1 || port > 65535) {
				throw std::runtime_error("server.port must be 1-65535");
			}
		}
		
		std::ostringstream oss;
		oss << host << ":" << port;
		server.listen.push_back(oss.str());
	}
	
	// Root directory
	if (doc.has_key(prefix + ".root")) {
		server.root = doc.get(prefix + ".root").str_value;
	}
	validate_path(server.root, "server.root");
	
	// Index file
	if (doc.has_key(prefix + ".index")) {
		const Value& index_val = doc.get(prefix + ".index");
		if (index_val.type == VALUE_STRING) {
			server.index = index_val.str_value;
		} else if (index_val.type == VALUE_ARRAY && !index_val.array_value.empty()) {
			server.index = index_val.array_value[0].str_value;
		}
	}
	
	// Error pages directory
	if (doc.has_key(prefix + ".error_pages")) {
		server.error_pages = doc.get(prefix + ".error_pages").str_value;
	}
	
	// Timeout
	if (doc.has_key(prefix + ".timeout")) {
		int timeout_val = get_integer(doc, prefix + ".timeout", "server.timeout");
		if (timeout_val <= 0) {
			throw std::runtime_error("server.timeout must be positive");
		}
		server.timeout = timeout_val;
	}
	
	// Max body size
	if (doc.has_key(prefix + ".max_body_size")) {
		int size_val = get_integer(doc, prefix + ".max_body_size", "server.max_body_size");
		if (size_val < 0) {
			throw std::runtime_error("server.max_body_size cannot be negative");
		}
		server.max_body_size = static_cast<size_t>(size_val);
	}
	
	// Load routes
	std::string routes_prefix = prefix + ".routes";
	size_t route_count = count_array_elements(doc, routes_prefix);
	
	for (size_t i = 0; i < route_count; ++i) {
		std::ostringstream oss;
		oss << routes_prefix << "." << i;
		server.routes.push_back(load_route(doc, oss.str()));
	}
	
	// Propagate server's max_body_size to routes that haven't set their own
	for (size_t i = 0; i < server.routes.size(); ++i) {
		if (server.routes[i].max_body_size == 0) {
			server.routes[i].max_body_size = server.max_body_size;
		}
	}
	
	// Propagate server's root to routes that haven't set their own
	for (size_t i = 0; i < server.routes.size(); ++i) {
		if (server.routes[i].root.empty()) {
			server.routes[i].root = server.root;
		}
	}
	
	// Propagate server's index to routes that haven't set their own
	for (size_t i = 0; i < server.routes.size(); ++i) {
		if (server.routes[i].index.empty()) {
			server.routes[i].index = server.index;
		}
	}
	
	return server;
}

GlobalConfig load_config(const Document& doc) {
	GlobalConfig config;
	
	// Global max_connections
	if (doc.has_key("max_connections")) {
		int max_conn = get_integer(doc, "max_connections", "max_connections");
		if (max_conn < 1 || max_conn > 100000) {
			throw std::runtime_error("max_connections must be 1-100000");
		}
		config.max_connections = static_cast<size_t>(max_conn);
	}
	
	// Load servers
	// Try [[server]] array first
	size_t server_count = count_array_elements(doc, "server");
	if (server_count > 0) {
		for (size_t i = 0; i < server_count; ++i) {
			std::ostringstream oss;
			oss << "server." << i;
			config.servers.push_back(load_server(doc, oss.str()));
		}
	} else {
		// Fallback: single [server] table
		// Check if any server.* key exists (even empty [server] block creates keys)
		std::vector<std::string> server_keys = doc.get_table_keys("server");
		if (!server_keys.empty() || doc.has_key("server.port") || doc.has_key("server.host")) {
			config.servers.push_back(load_server(doc, "server"));
		}
	}
	
	// Require at least one server
	if (config.servers.empty()) {
		throw std::runtime_error("Configuration must contain at least one server block");
	}
	
	return config;
}

} // namespace config
