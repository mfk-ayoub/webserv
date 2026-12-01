#include "handler/CGIHandler.hpp"
#include "config/Config.hpp"
#include "server/Connection.hpp"
#include "http/Request.hpp"
#include "http/Response.hpp"
#include "server/TimeSource.hpp"
#include <sys/wait.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>

class MockTime : public server::TimeSource {
public:
	time_t now() const { return 1000; }
};

int main() {
	std::printf("=== CGI Integration Test ===\n\n");
	std::printf("Testing CGI process launch and reaping...\n\n");
	
	// Setup connection
	MockTime time;
	server::Connection::TimeoutConfig timeout;
	server::Connection conn;
	struct sockaddr_storage peer;
	std::memset(&peer, 0, sizeof(peer));
	conn.init(-1, &time, &timeout, NULL, peer, NULL, NULL);  // NULL event_source/pool for unit test
	
	// Get absolute path
	char cwd[1024];
	if (!getcwd(cwd, sizeof(cwd))) {
		std::printf("FAIL - cannot get cwd\n");
		return 1;
	}
	std::string abs_root = std::string(cwd) + "/test/cgi-bin";
	
	// Test 1: GET request
	std::printf("Test 1: GET request (hello.py)... ");
	{
		static const char path_str[] = "/hello.py";
		http::Request request;
		request.method = http::GET;
		request.path = parser::StringView(path_str, std::strlen(path_str));
		static const char version_str[] = "HTTP/1.0";
		request.version = parser::StringView(version_str, std::strlen(version_str));
		
		config::RouteConfig route;
		route.cgi_enabled = true;
		route.root = abs_root;
		route.methods.insert(http::GET);
		
		handler::CGIHandler handler;
		http::Response response;
		bool result = handler.process(request, route, response, conn);
		
		if (!result) {
			std::printf("FAIL - %s\n", response.body().c_str());
			return 1;
		}
		
		if (!conn.has_cgi_process()) {
			std::printf("FAIL - no process\n");
			return 1;
		}
		
		if (conn.state() != server::CONN_CGI_READING) {
			std::printf("FAIL - wrong state\n");
			return 1;
		}
		
		std::printf("OK (pid=%d)\n", conn.cgi_pid());
		sleep(1);
		conn.reap_cgi_process();
	}
	
	// Test 2: POST with body
	std::printf("Test 2: POST with body (echo.py)... ");
	{
		static const char path_str[] = "/echo.py";
		http::Request request;
		request.method = http::POST;
		request.path = parser::StringView(path_str, std::strlen(path_str));
		static const char version_str[] = "HTTP/1.0";
		request.version = parser::StringView(version_str, std::strlen(version_str));
		request.body = "Test POST data";
		
		config::RouteConfig route;
		route.cgi_enabled = true;
		route.root = abs_root;
		route.methods.insert(http::POST);
		
		handler::CGIHandler handler;
		http::Response response;
		bool result = handler.process(request, route, response, conn);
		
		if (!result) {
			std::printf("FAIL - %s\n", response.body().c_str());
			return 1;
		}
		
		if (conn.state() != server::CONN_CGI_WRITING) {
			std::printf("FAIL - expected CGI_WRITING\n");
			return 1;
		}
		
		std::printf("OK\n");
		sleep(1);
		conn.reap_cgi_process();
	}
	
	// Test 3: Missing script (404)
	std::printf("Test 3: Missing script (404)... ");
	{
		static const char path_str[] = "/nonexistent.py";
		http::Request request;
		request.method = http::GET;
		request.path = parser::StringView(path_str, std::strlen(path_str));
		static const char version_str[] = "HTTP/1.0";
		request.version = parser::StringView(version_str, std::strlen(version_str));
		
		config::RouteConfig route;
		route.cgi_enabled = true;
		route.root = abs_root;
		route.methods.insert(http::GET);
		
		handler::CGIHandler handler;
		http::Response response;
		bool result = handler.process(request, route, response, conn);
		
		if (result) {
			std::printf("FAIL - should return false\n");
			return 1;
		}
		
		if (response.status_code() != 404) {
			std::printf("FAIL - expected 404, got %d\n", response.status_code());
			return 1;
		}
		
		std::printf("OK\n");
	}
	
	// Test 4: Process reaping
	std::printf("Test 4: Process reaping... ");
	{
		static const char path_str[] = "/hello.py";
		http::Request request;
		request.method = http::GET;
		request.path = parser::StringView(path_str, std::strlen(path_str));
		static const char version_str[] = "HTTP/1.0";
		request.version = parser::StringView(version_str, std::strlen(version_str));
		
		config::RouteConfig route;
		route.cgi_enabled = true;
		route.root = abs_root;
		route.methods.insert(http::GET);
		
		handler::CGIHandler handler;
		http::Response response;
		handler.process(request, route, response, conn);
		
		pid_t pid = conn.cgi_pid();
		if (pid <= 0) {
			std::printf("FAIL - no process\n");
			return 1;
		}
		
		sleep(1);
		conn.reap_cgi_process();
		
		if (conn.cgi_pid() != 0) {
			std::printf("FAIL - not reaped\n");
			return 1;
		}
		
		std::printf("OK\n");
	}
	
	std::printf("\n=== All CGI tests PASSED ===\n");
	return 0;
}
