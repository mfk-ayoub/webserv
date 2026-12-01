#include "handler/UploadHandler.hpp"
#include "http/Request.hpp"
#include "http/Response.hpp"
#include "config/Config.hpp"
#include "server/Connection.hpp"
#include <iostream>
#include <cstdlib>
#include <sys/stat.h>

int main() {
	system("rm -rf /tmp/test_sanitize && mkdir -p /tmp/test_sanitize");
	
	handler::UploadHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.upload_dir = "/tmp/test_sanitize";
	route.max_body_size = 1024 * 1024;
	
	// Test the problematic path
	request.method = http::POST;
	request.path = parser::StringView("/upload/../../../etc/passwd", 28);
	request.headers["content-length"] = "10";
	request.body = "malicious!";
	
	std::cout << "Testing path: /upload/../../../etc/passwd" << std::endl;
	bool result = handler.process(request, route, response, conn);
	
	std::cout << "Result: " << (result ? "SUCCESS" : "FAILURE") << std::endl;
	std::cout << "Status: " << response.status_code() << std::endl;
	std::cout << "Location: " << response.get_header("Location") << std::endl;
	
	std::cout << "\nFiles in upload directory:" << std::endl;
	system("ls -la /tmp/test_sanitize/");
	
	return 0;
}
