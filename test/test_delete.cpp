#include "handler/StaticFileHandler.hpp"
#include "http/Request.hpp"
#include "http/Response.hpp"
#include "config/Config.hpp"
#include "server/Connection.hpp"
#include <iostream>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <fcntl.h>

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(cond, msg) do { \
	if (!(cond)) { \
		std::cerr << "✗ FAIL: " << msg << std::endl; \
		return; \
	} \
} while(0)

#define TEST(name) \
	static void test_##name(); \
	static struct TestReg_##name { \
		TestReg_##name() { test_##name(); tests_run++; } \
	} reg_##name; \
	static void test_##name()

// Helper: create test file
static void create_file(const char* path, const char* content) {
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd >= 0) {
		ssize_t n = write(fd, content, strlen(content));
		(void)n; // Suppress unused warning
		close(fd);
	}
}

// Helper: check file exists
static bool file_exists(const char* path) {
	struct stat st;
	return stat(path, &st) == 0;
}

TEST(delete_existing_file) {
	std::cout << "Test: DELETE existing file..." << std::endl;
	
	// Setup
	int ret = system("mkdir -p /tmp/test_delete");
	(void)ret;
	create_file("/tmp/test_delete/file.txt", "test content");
	ASSERT(file_exists("/tmp/test_delete/file.txt"), "Setup failed: file not created");
	
	// Build request
	handler::StaticFileHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.root = "/tmp/test_delete";
	request.method = http::DELETE;
	request.path = parser::StringView("/file.txt", 9);
	
	// Execute
	bool result = handler.process(request, route, response, conn);
	
	// Verify
	ASSERT(result == true, "Handler returned false");
	ASSERT(response.status_code() == 204, "Expected 204 No Content");
	ASSERT(!file_exists("/tmp/test_delete/file.txt"), "File still exists after DELETE");
	
	std::cout << "✓ PASS" << std::endl;
	tests_passed++;
}

TEST(delete_nonexistent_file) {
	std::cout << "Test: DELETE non-existent file (404)..." << std::endl;
	
	// Setup
	int ret = system("mkdir -p /tmp/test_delete");
	(void)ret;
	
	// Build request
	handler::StaticFileHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.root = "/tmp/test_delete";
	request.method = http::DELETE;
	request.path = parser::StringView("/nosuchfile.txt", 15);
	
	// Execute
	bool result = handler.process(request, route, response, conn);
	
	// Verify
	ASSERT(result == false, "Handler returned true for missing file");
	ASSERT(response.status_code() == 404, "Expected 404 Not Found");
	
	std::cout << "✓ PASS" << std::endl;
	tests_passed++;
}

TEST(delete_directory_forbidden) {
	std::cout << "Test: DELETE directory (403)..." << std::endl;
	
	// Setup
	int ret = system("mkdir -p /tmp/test_delete/subdir");
	(void)ret;
	
	// Build request
	handler::StaticFileHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.root = "/tmp/test_delete";
	request.method = http::DELETE;
	request.path = parser::StringView("/subdir", 7);
	
	// Execute
	bool result = handler.process(request, route, response, conn);
	
	// Verify
	ASSERT(result == false, "Handler returned true for directory");
	ASSERT(response.status_code() == 403, "Expected 403 Forbidden");
	ASSERT(file_exists("/tmp/test_delete/subdir"), "Directory was deleted");
	
	std::cout << "✓ PASS" << std::endl;
	tests_passed++;
}

TEST(delete_path_escape_attempt) {
	std::cout << "Test: DELETE path escape (403)..." << std::endl;
	
	// Setup
	int ret = system("mkdir -p /tmp/test_delete");
	(void)ret;
	create_file("/tmp/sensitive.txt", "secret data");
	
	// Build request - try to escape root
	handler::StaticFileHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.root = "/tmp/test_delete";
	request.method = http::DELETE;
	request.path = parser::StringView("/../sensitive.txt", 17);
	
	// Execute
	bool result = handler.process(request, route, response, conn);
	
	// Verify
	ASSERT(result == false, "Handler returned true for escape attempt");
	ASSERT(response.status_code() == 403, "Expected 403 Forbidden");
	ASSERT(file_exists("/tmp/sensitive.txt"), "File outside root was deleted!");
	
	// Cleanup
	unlink("/tmp/sensitive.txt");
	
	std::cout << "✓ PASS" << std::endl;
	tests_passed++;
}

int main() {
	std::cout << "=== DELETE Method Tests ===" << std::endl;
	
	// Tests auto-register and run
	std::cout << "\nTests run: " << tests_run << std::endl;
	std::cout << "Tests passed: " << tests_passed << std::endl;
	
	if (tests_passed == tests_run) {
		std::cout << "✓ ALL TESTS PASSED" << std::endl;
		return 0;
	} else {
		std::cerr << "✗ SOME TESTS FAILED" << std::endl;
		return 1;
	}
}
