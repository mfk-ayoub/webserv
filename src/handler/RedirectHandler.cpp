#include "handler/RedirectHandler.hpp"
#include <sstream>

namespace handler {

RedirectHandler::RedirectHandler() {}

RedirectHandler::~RedirectHandler() {}

bool RedirectHandler::process(const http::Request& request,
                               const config::RouteConfig& route,
                               http::Response& response,
                               server::Connection& connection) {
	(void)request;  // Unused for redirects
	(void)connection;  // Unused for redirects
	
	// Validate redirect configuration
	if (route.redirect_to.empty()) {
		response = http::Response::error(500, "Redirect target not configured");
		return false;
	}
	
	// Set status code (default to 302 if not specified or invalid)
	int code = route.redirect_code;
	if (code != 301 && code != 302) {
		code = 302;
	}
	response.set_status(code);
	
	// Set Location header
	response.set_header("Location", route.redirect_to);
	
	// Set content type
	response.set_content_type("text/html");
	
	// Generate minimal HTML body with link
	std::ostringstream body;
	body << "<html><head><title>" << code;
	if (code == 301) {
		body << " Moved Permanently";
	} else {
		body << " Found";
	}
	body << "</title></head><body><h1>";
	if (code == 301) {
		body << "Moved Permanently";
	} else {
		body << "Found";
	}
	body << "</h1><p>The resource has been moved to "
	     << "<a href=\"" << route.redirect_to << "\">"
	     << route.redirect_to << "</a>.</p>"
	     << "<hr><p>webserv/1.0</p></body></html>";
	
	response.set_body(body.str());
	
	return true;
}

} // namespace handler
