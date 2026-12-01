#ifndef HANDLER_REDIRECTHANDLER_HPP
#define HANDLER_REDIRECTHANDLER_HPP

#include "handler/Handler.hpp"

namespace handler {

/**
 * Redirect handler: HTTP 301/302 redirects.
 * 
 * Generates redirect response with Location header.
 * Simplest handler - no file I/O, pure response generation.
 */
class RedirectHandler : public Handler {
public:
	RedirectHandler();
	virtual ~RedirectHandler();
	
	/**
	 * Generate redirect response.
	 * 
	 * Sets:
	 * - Status code (301/302 from route.redirect_code)
	 * - Location header (route.redirect_to)
	 * - Minimal HTML body with link
	 */
	virtual bool process(const http::Request& request,
	                     const config::RouteConfig& route,
	                     http::Response& response,
	                     server::Connection& connection);
};

} // namespace handler

#endif // HANDLER_REDIRECTHANDLER_HPP
