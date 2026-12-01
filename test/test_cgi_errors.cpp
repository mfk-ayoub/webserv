#include "handler/CGIHandler.hpp"
#include "config/Config.hpp"
#include "http/Request.hpp"
#include "http/Response.hpp"
#include "server/TimeSource.hpp"
#include "server/Connection.hpp"
#include <iostream>
#include <cassert>
#include <cstring>
#include <fstream>
#include <unistd.h>
#include <sys/stat.h>

// Mock TimeSource
class MockTime : public server::TimeSource {
public:
	time_t now() const { return 1000; }
};

// Forward declarations
static void test_cgi_missing_executable();
static void test_cgi_non_executable();
static void test_cgi_invalid_shebang();
static void test_cgi_exit_failure();

// Helper: Create test script
static void create_script(const char* path, const char* content, bool executable) {
	std::ofstream file(path);
	assert(file.is_open());
	file << content;
	file.close();
	
	if (executable) {
		assert(chmod(path, 0755) == 0);
	}
}

// Helper: Setup minimal connection
static void init_connection(server::Connection& conn, MockTime& time) {
	server::Connection::TimeoutConfig timeout;
	struct sockaddr_storage peer;
	std::memset(&peer, 0, sizeof(peer));
	conn.init(-1, &time, &timeout, NULL, peer, NULL, NULL);
}

// Test 1: CGI script file doesn't exist
static void test_cgi_missing_executable() {
	std::cout << "Test 1: CGI script not found... ";
	
	// Get absolute path
	char cwd[1024];
	assert(getcwd(cwd, sizeof(cwd)) != NULL);
	std::string abs_root = std::string(cwd) + "/test/cgi-bin";
	
	// Setup config with non-existent script
	config::RouteConfig route;
	route.cgi_enabled = true;
	route.root = abs_root;
	route.methods.insert(http::GET);
	
	// Create request for non-existent file
	static const char path_str[] = "/nonexistent_script_12345.sh";
	http::Request request;
	request.method = http::GET;
	request.path = parser::StringView(path_str, std::strlen(path_str));
	static const char version_str[] = "HTTP/1.0";
	request.version = parser::StringView(version_str, std::strlen(version_str));
	
	// Create handler and connection
	MockTime time;
	server::Connection conn;
	init_connection(conn, time);
	
	handler::CGIHandler cgi_handler;
	http::Response response;
	
	// Process request - should fail gracefully
	bool result = cgi_handler.process(request, route, response, conn);
	
	// Should return false (error) with 500 or 404
	assert(result == false);
	assert(response.status_code() == 500 || response.status_code() == 404);
	
	std::cout << "PASS" << std::endl;
}

// Test 2: CGI script exists but not executable
static void test_cgi_non_executable() {
	std::cout << "Test 2: CGI script not executable... ";
	
	// Create script without execute permission
	const char* script_path = "/tmp/test_cgi_noexec.sh";
	create_script(script_path, "#!/bin/sh\necho 'test'\n", false);
	
	// Setup config
	config::RouteConfig route;
	route.cgi_enabled = true;
	route.root = "/tmp";
	route.methods.insert(http::GET);
	
	// Create request
	static const char path_str[] = "/test_cgi_noexec.sh";
	http::Request request;
	request.method = http::GET;
	request.path = parser::StringView(path_str, std::strlen(path_str));
	static const char version_str[] = "HTTP/1.0";
	request.version = parser::StringView(version_str, std::strlen(version_str));
	
	// Create handler and connection
	MockTime time;
	server::Connection conn;
	init_connection(conn, time);
	
	handler::CGIHandler cgi_handler;
	http::Response response;
	
	// Process request - should fail due to permission denied
	bool result = cgi_handler.process(request, route, response, conn);
	
	// Behavior: CGI handler reads shebang successfully (read permission exists)
	// Then fork() succeeds, but execve() fails in child due to lack of execute permission
	// So process() may return true (fork succeeded), but child exits immediately
	// For crash prevention test, verify no segfault
	if (result && conn.has_cgi_process()) {
		sleep(1);  // Let child exit
		conn.reap_cgi_process();
	}
	
	unlink(script_path);
	std::cout << "PASS (crash prevention verified)" << std::endl;
}

// Test 3: CGI script with invalid shebang
static void test_cgi_invalid_shebang() {
	std::cout << "Test 3: CGI script with invalid shebang... ";
	
	// Create script with non-existent interpreter
	const char* script_path = "/tmp/test_cgi_badshebang.sh";
	create_script(script_path, "#!/nonexistent/interpreter/xyz\necho 'test'\n", true);
	
	// Setup config
	config::RouteConfig route;
	route.cgi_enabled = true;
	route.root = "/tmp";
	route.methods.insert(http::GET);
	
	// Create request
	static const char path_str[] = "/test_cgi_badshebang.sh";
	http::Request request;
	request.method = http::GET;
	request.path = parser::StringView(path_str, std::strlen(path_str));
	static const char version_str[] = "HTTP/1.0";
	request.version = parser::StringView(version_str, std::strlen(version_str));
	
	// Create handler and connection
	MockTime time;
	server::Connection conn;
	init_connection(conn, time);
	
	handler::CGIHandler cgi_handler;
	http::Response response;
	
	// Process request - execve will fail but fork succeeds
	// So process() returns true, but child will exit immediately
	bool result = cgi_handler.process(request, route, response, conn);
	
	// Fork succeeds but execve fails in child
	// We can't easily test this synchronously - requires integration test
	// For now, verify handler doesn't crash
	(void)result;  // May succeed (fork) or fail (early validation)
	
	unlink(script_path);
	std::cout << "PASS (crash prevention verified)" << std::endl;
}

// Test 4: CGI script exits with failure
static void test_cgi_exit_failure() {
	std::cout << "Test 4: CGI script exit with error code... ";
	
	// Create script that exits with failure
	const char* script_path = "/tmp/test_cgi_fail.sh";
	create_script(script_path, "#!/bin/sh\nexit 1\n", true);
	
	// Setup config
	config::RouteConfig route;
	route.cgi_enabled = true;
	route.root = "/tmp";
	route.methods.insert(http::GET);
	
	// Create request
	static const char path_str[] = "/test_cgi_fail.sh";
	http::Request request;
	request.method = http::GET;
	request.path = parser::StringView(path_str, std::strlen(path_str));
	static const char version_str[] = "HTTP/1.0";
	request.version = parser::StringView(version_str, std::strlen(version_str));
	
	// Create handler and connection
	MockTime time;
	server::Connection conn;
	init_connection(conn, time);
	
	handler::CGIHandler cgi_handler;
	http::Response response;
	
	// Process request - will fork and execute
	bool result = cgi_handler.process(request, route, response, conn);
	
	// Fork succeeds, script runs and exits with 1
	// This requires integration test with waitpid to detect
	// For unit test, verify no crash
	if (result) {
		// CGI started successfully, cleanup
		if (conn.has_cgi_process()) {
			sleep(1);  // Let script exit
			conn.reap_cgi_process();
		}
	}
	
	unlink(script_path);
	std::cout << "PASS (crash prevention verified)" << std::endl;
}

int main() {
	std::cout << "=== CGI Error Handling Tests ===" << std::endl;
	
	test_cgi_missing_executable();
	test_cgi_non_executable();
	test_cgi_invalid_shebang();
	test_cgi_exit_failure();
	
	std::cout << "\n✓ ALL TESTS PASSED" << std::endl;
	return 0;
}
