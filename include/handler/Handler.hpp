#ifndef HANDLER_HANDLER_HPP
#define HANDLER_HANDLER_HPP

#include "http/Request.hpp"
#include "http/Response.hpp"
#include "config/Config.hpp"

namespace server {
	class Connection;
}

namespace handler {

/**
 * Base handler interface.
 * Handlers process requests and generate responses based on route config.
 * 
 * Design: Orthogonal composition - each handler type is independent,
 * router selects appropriate handler based on route configuration.
 */
class Handler {
public:
	virtual ~Handler() {}
	
	/**
	 * Check if this handler corresponds to the given request.
	 * Optional filter - if not overridden, always returns true.
	 * 
	 * Example: CGI handler checks file extension.
	 */
	virtual bool corresponds(const http::Request& request) const {
		(void)request;
		return true;
	}
	
	/**
	 * Process request and generate response.
	 * 
	 * @param request Parsed HTTP request
	 * @param route Route configuration
	 * @param response Output response object
	 * @param connection Connection object (for file streaming setup)
	 * @return true on success, false on error (response will contain error)
	 */
	virtual bool process(const http::Request& request,
	                     const config::RouteConfig& route,
	                     http::Response& response,
	                     server::Connection& connection) = 0;
};

} // namespace handler

#endif // HANDLER_HANDLER_HPP
