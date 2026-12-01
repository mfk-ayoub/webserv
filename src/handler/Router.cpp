#include "handler/Router.hpp"
#include "handler/CGIHandler.hpp"
#include "handler/RedirectHandler.hpp"
#include "handler/StaticFileHandler.hpp"
#include "handler/UploadHandler.hpp"
#include "server/Trace.hpp"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace handler {

Router::Router(const config::ServerConfig& server_config)
	: server_config_(server_config)
	, redirect_handler_(new RedirectHandler())
	, static_handler_(new StaticFileHandler())
	, upload_handler_(new UploadHandler())
	, cgi_handler_(new CGIHandler()) {
}

Router::~Router() {
	delete redirect_handler_;
	delete static_handler_;
	delete upload_handler_;
	delete cgi_handler_;
}

bool Router::route(const http::Request& request, http::Response& response,
                   server::Connection& connection) {
	TRACE("Router", (std::string("Routing request for path: \"") + request.path.to_string() + "\"").c_str());
	
	// 1. Find matching route
	const config::RouteConfig* route = match_route(request.path.to_string());
	if (route == NULL) {
		TRACE("Router", "No route matched - returning 404");
		response = generate_error(404, "Resource not found");
		return false;
	}
	
	// 2. Validate HTTP method
	if (!validate_method(request, *route, response)) {
		// Replace with custom error page if configured
		if (response.status_code() >= 400) {
			response = generate_error(response.status_code(), response.reason_phrase());
		}
		return false;
	}
	
	// 2b. Validate request body size against route limit
	if (route->max_body_size > 0 && request.body.size() > route->max_body_size) {
		response = generate_error(413, "Payload Too Large");
		return false;
	}
	
	// 3. Select handler based on route config AND request method
	Handler* h = select_handler(request, *route);
	if (h == NULL) {
		response = generate_error(501, "Handler not implemented");
		return false;
	}
	
	// 4. Check handler correspondence (optional filter)
	if (!h->corresponds(request)) {
		response = generate_error(404, "Handler does not correspond");
		return false;
	}
	
	// 5. Process request
	bool result = h->process(request, *route, response, connection);
	
	// 6. Replace error responses with custom error pages if configured
	if (!result && response.status_code() >= 400) {
		response = generate_error(response.status_code(), response.reason_phrase());
	}
	
	return result;
}

const config::RouteConfig* Router::match_route(const std::string& path) const {
	{ std::ostringstream oss; oss << "match_route for path: \"" << path << "\", routes count: " << server_config_.routes.size(); TRACE("Router", oss.str().c_str()); }
	
	// Longest-prefix match
	// Algorithm: iterate routes, find longest path that is prefix of request path
	
	const config::RouteConfig* best_match = NULL;
	size_t best_length = 0;
	
	for (size_t i = 0; i < server_config_.routes.size(); ++i) {
		const config::RouteConfig& route = server_config_.routes[i];
		const std::string& route_path = route.path;
		
		{ std::ostringstream oss; oss << "Checking route " << i << ": \"" << route_path << "\""; TRACE("Router", oss.str().c_str()); }
		
		// Check if route_path is prefix of path
		// Must either be exact match OR path continues with '/'
		// e.g., route "/files" should match "/files" and "/files/foo" but NOT "/filesabc"
		bool is_match = false;
		if (path == route_path) {
			// Exact match
			is_match = true;
		} else if (path.size() > route_path.size() && 
		           path.find(route_path) == 0 && 
		           path[route_path.size()] == '/') {
			// Prefix match with path separator
			is_match = true;
		} else if (route_path == "/") {
			// Root route matches everything
			is_match = true;
		}
		
		if (is_match) {
			{ std::ostringstream oss; oss << "Route " << i << " matches (prefix)"; TRACE("Router", oss.str().c_str()); }
			// Prefix match - check if longest so far
			if (route_path.size() > best_length) {
				best_match = &route;
				best_length = route_path.size();
				{ std::ostringstream oss; oss << "Route " << i << " is new best match (length=" << best_length << ")"; TRACE("Router", oss.str().c_str()); }
			}
		}
	}
	
	if (best_match) {
		TRACE("Router", (std::string("Best match found: \"") + best_match->path + "\"").c_str());
	} else {
		TRACE("Router", "No match found");
	}
	
	return best_match;
}

bool Router::validate_method(const http::Request& request,
                              const config::RouteConfig& route,
                              http::Response& response) {
	// Check if request method is in route's allowed methods
	if (route.methods.empty()) {
		// No method restriction - allow all
		return true;
	}
	
	if (route.methods.find(request.method) != route.methods.end()) {
		// Method allowed
		return true;
	}
	
	// HEAD is allowed wherever GET is allowed
	if (request.method == http::HEAD && route.methods.find(http::GET) != route.methods.end()) {
		return true;
	}
	
	// Method not allowed - generate 405 with Allow header
	response.set_status(405);
	response.set_content_type("text/html");
	
	// Build Allow header: "GET, HEAD, POST, DELETE"
	std::string allow;
	for (std::set<http::Method>::const_iterator it = route.methods.begin();
	     it != route.methods.end(); ++it) {
		if (!allow.empty()) {
			allow += ", ";
		}
		switch (*it) {
			case http::GET: 
				allow += "GET";
				// GET implies HEAD
				if (allow.find("HEAD") == std::string::npos) {
					allow += ", HEAD";
				}
				break;
			case http::HEAD: allow += "HEAD"; break;
			case http::POST: allow += "POST"; break;
			case http::DELETE: allow += "DELETE"; break;
			default: break;
		}
	}
	response.set_header("Allow", allow);
	
	// Error body
	std::string body = "<html><head><title>405 Method Not Allowed</title></head>"
	                   "<body><h1>405 Method Not Allowed</h1>"
	                   "<p>Allowed methods: " + allow + "</p>"
	                   "<hr><p>webserv/1.0</p></body></html>";
	response.set_body(body);
	
	return false;
}

Handler* Router::select_handler(const http::Request& request, const config::RouteConfig& route) {
	// Priority order:
	// 1. Redirect (if redirect_to is set)
	// 2. CGI (if cgi_enabled)
	// 3. Upload (if upload_dir is set and method is POST)
	// 4. Static (default - handles GET, DELETE)
	
	if (!route.redirect_to.empty()) {
		TRACE("Router", "select_handler: redirect");
		return redirect_handler_;
	}
	
	if (route.cgi_enabled) {
		TRACE("Router", "select_handler: CGI");
		return cgi_handler_;
	}
	
	// Upload handler only for POST with upload_dir configured
	if (!route.upload_dir.empty() && request.method == http::POST) {
		TRACE("Router", "select_handler: upload");
		return upload_handler_;
	}
	
	// Static handler for GET, DELETE, and other methods
	TRACE("Router", "select_handler: static");
	return static_handler_;
}

http::Response Router::generate_error(int code, const std::string& message) const {
	// Try custom error page from error_pages directory
	if (!server_config_.error_pages.empty()) {
		std::ostringstream path;
		path << server_config_.error_pages;
		if (server_config_.error_pages[server_config_.error_pages.size() - 1] != '/') {
			path << '/';
		}
		path << code << ".html";
		
		std::string filepath = path.str();
		
		// Check if custom error page exists and is readable
		if (access(filepath.c_str(), R_OK) == 0) {
			std::ifstream file(filepath.c_str());
			if (file.is_open()) {
				std::ostringstream content;
				content << file.rdbuf();
				file.close();
				
				http::Response resp;
				resp.set_status(code);
				resp.set_content_type("text/html");
				resp.set_body(content.str());
				return resp;
			}
		}
	}
	
	// Fall back to default error page
	return http::Response::error(code, message);
}

} // namespace handler
