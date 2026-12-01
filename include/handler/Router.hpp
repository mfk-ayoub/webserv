#ifndef HANDLER_ROUTER_HPP
#define HANDLER_ROUTER_HPP

#include "handler/Handler.hpp"
#include "config/Config.hpp"
#include "http/Request.hpp"
#include "http/Response.hpp"
#include <vector>

namespace server {
	class Connection;
}

namespace handler {

/**
 * Router: request dispatcher based on URL path matching.
 * 
 * Performs longest-prefix match on configured routes,
 * validates HTTP method, selects appropriate handler.
 * 
 * Design: Composition of handlers, single responsibility.
 */
class Router {
public:
	explicit Router(const config::ServerConfig& server_config);
	~Router();
	
	/**
	 * Route request to appropriate handler.
	 * 
	 * Algorithm:
	 * 1. Find matching route (longest prefix match)
	 * 2. Validate HTTP method (return 405 if not allowed)
	 * 3. Select handler type (redirect/static/upload/cgi)
	 * 4. Call handler->process()
	 * 
	 * @param request Parsed HTTP request
	 * @param response Output response object
	 * @param connection Connection object (for file streaming)
	 * @return true on success, false on error
	 */
	bool route(const http::Request& request, http::Response& response,
	           server::Connection& connection);
	
private:
	const config::ServerConfig& server_config_;
	
	// Handler instances (owned by router, created in constructor)
	Handler* redirect_handler_;
	Handler* static_handler_;
	Handler* upload_handler_;
	Handler* cgi_handler_;
	
	// Route matching
	const config::RouteConfig* match_route(const std::string& path) const;
	
	// Method validation
	bool validate_method(const http::Request& request,
	                     const config::RouteConfig& route,
	                     http::Response& response);
	
	// Handler selection based on request method and route config
	Handler* select_handler(const http::Request& request, const config::RouteConfig& route);
	
	// Generate error response (tries custom page from error_pages dir, falls back to default)
	http::Response generate_error(int code, const std::string& message) const;
	
	// Disable copy
	Router(const Router&);
	Router& operator=(const Router&);
};

} // namespace handler

#endif // HANDLER_ROUTER_HPP
