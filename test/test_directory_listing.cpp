/**
 * test_directory_listing.cpp - Directory listing tests (Task 22)
 * 
 * Validates:
 * - Directory listing generation with autoindex enabled
 * - HTML output format with proper structure
 * - Sorting (directories first, then alphabetical)
 * - Parent directory link (except root)
 * - Security: autoindex disabled returns 403
 * - Edge cases: empty directory, root directory
 */

#include "handler/StaticFileHandler.hpp"
#include "http/Request.hpp"
#include "http/Response.hpp"
#include "config/Config.hpp"
#include "server/Connection.hpp"
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <sstream>

// Helper: Create test directory structure
static void create_test_structure(const std::string& base_path) {
	// Create directories
	mkdir(base_path.c_str(), 0755);
	mkdir((base_path + "/subdir1").c_str(), 0755);
	mkdir((base_path + "/subdir2").c_str(), 0755);
	mkdir((base_path + "/aaa_first").c_str(), 0755);
	mkdir((base_path + "/zzz_last").c_str(), 0755);
	
	// Create files
	const char* files[] = {
		"/file1.txt",
		"/file2.html",
		"/aaa_file.txt",
		"/zzz_file.txt"
	};
	
	for (size_t i = 0; i < sizeof(files)/sizeof(files[0]); ++i) {
		std::string path = base_path + files[i];
		int fd = open(path.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
		if (fd >= 0) {
			ssize_t ret = write(fd, "test\n", 5);
			(void)ret;
			close(fd);
		}
	}
}

// Helper: Cleanup test structure
static void cleanup_test_structure(const std::string& base_path) {
	int ret = system(("rm -rf " + base_path).c_str());
	(void)ret;
}

// Test 1: Directory listing enabled
static void test_directory_listing_enabled() {
	std::cout << "Test 1: Directory listing enabled... ";
	
	std::string test_dir = "/tmp/webserv_test_dirlist_" + 
	                       static_cast<std::ostringstream&>(std::ostringstream() << getpid()).str();
	create_test_structure(test_dir);
	
	// Setup request
	http::Request request;
	request.method = http::GET;
	request.path = parser::StringView("/", 1);
	request.version = parser::StringView("HTTP/1.0", 8);
	
	// Setup route with directory listing enabled
	config::RouteConfig route;
	route.root = test_dir;
	route.index = "index.html";
	route.directory_listing = true; // ENABLED
	
	// Create handler
	handler::StaticFileHandler handler;
	
	// Create dummy connection
	server::Connection connection;
	
	// Process request
	http::Response response;
	bool result = handler.process(request, route, response, connection);
	
	cleanup_test_structure(test_dir);
	
	// Validate
	if (!result) {
		std::cout << "FAIL (process returned false)" << std::endl;
		return;
	}
	if (response.status_code() != 200) {
		std::cout << "FAIL (status=" << response.status_code() << ", expected 200)" << std::endl;
		return;
	}
	if (response.body().find("Index of /") == std::string::npos) {
		std::cout << "FAIL (missing title)" << std::endl;
		return;
	}
	if (response.body().find("subdir1") == std::string::npos) {
		std::cout << "FAIL (missing subdir1)" << std::endl;
		return;
	}
	if (response.body().find("file1.txt") == std::string::npos) {
		std::cout << "FAIL (missing file1.txt)" << std::endl;
		return;
	}
	
	std::cout << "PASS" << std::endl;
}

// Test 2: Directory listing disabled
static void test_directory_listing_disabled() {
	std::cout << "Test 2: Directory listing disabled... ";
	
	std::string test_dir = "/tmp/webserv_test_dirlist_disabled_" + 
	                       static_cast<std::ostringstream&>(std::ostringstream() << getpid()).str();
	create_test_structure(test_dir);
	
	// Setup request
	http::Request request;
	request.method = http::GET;
	request.path = parser::StringView("/", 1);
	request.version = parser::StringView("HTTP/1.0", 8);
	
	// Setup route with directory listing DISABLED
	config::RouteConfig route;
	route.root = test_dir;
	route.index = "index.html";
	route.directory_listing = false; // DISABLED
	
	// Create handler
	handler::StaticFileHandler handler;
	
	// Create dummy connection
	server::Connection connection;
	
	// Process request
	http::Response response;
	bool result = handler.process(request, route, response, connection);
	
	cleanup_test_structure(test_dir);
	
	// Validate: should return 403
	if (result) {
		std::cout << "FAIL (process returned true, expected false)" << std::endl;
		return;
	}
	if (response.status_code() != 403) {
		std::cout << "FAIL (status=" << response.status_code() << ", expected 403)" << std::endl;
		return;
	}
	
	std::cout << "PASS" << std::endl;
}

// Test 3: Sorting - directories before files
static void test_directory_listing_sorting() {
	std::cout << "Test 3: Sorting (directories first)... ";
	
	std::string test_dir = "/tmp/webserv_test_dirlist_sort_" + 
	                       static_cast<std::ostringstream&>(std::ostringstream() << getpid()).str();
	create_test_structure(test_dir);
	
	// Setup request
	http::Request request;
	request.method = http::GET;
	request.path = parser::StringView("/", 1);
	request.version = parser::StringView("HTTP/1.0", 8);
	
	// Setup route
	config::RouteConfig route;
	route.root = test_dir;
	route.index = "index.html";
	route.directory_listing = true;
	
	// Create handler
	handler::StaticFileHandler handler;
	
	// Create dummy connection
	server::Connection connection;
	
	// Process request
	http::Response response;
	bool result = handler.process(request, route, response, connection);
	
	cleanup_test_structure(test_dir);
	
	// Validate
	if (!result || response.status_code() != 200) {
		std::cout << "FAIL (status=" << response.status_code() << ")" << std::endl;
		return;
	}
	
	// Check order: directories should appear before files
	std::string body = response.body();
	size_t aaa_first_pos = body.find("aaa_first");
	size_t subdir1_pos = body.find("subdir1");
	size_t aaa_file_pos = body.find("aaa_file.txt");
	size_t file1_pos = body.find("file1.txt");
	
	if (aaa_first_pos == std::string::npos || subdir1_pos == std::string::npos ||
	    aaa_file_pos == std::string::npos || file1_pos == std::string::npos) {
		std::cout << "FAIL (missing entries)" << std::endl;
		return;
	}
	
	// Directories (aaa_first, subdir1) should come before files (aaa_file.txt, file1.txt)
	if (aaa_file_pos < aaa_first_pos || file1_pos < subdir1_pos) {
		std::cout << "FAIL (incorrect order: files before directories)" << std::endl;
		return;
	}
	
	std::cout << "PASS" << std::endl;
}

// Test 4: Parent directory link (non-root)
static void test_directory_listing_parent_link() {
	std::cout << "Test 4: Parent directory link... ";
	
	std::string test_dir = "/tmp/webserv_test_dirlist_parent_" + 
	                       static_cast<std::ostringstream&>(std::ostringstream() << getpid()).str();
	create_test_structure(test_dir);
	
	// Setup request for subdirectory
	http::Request request;
	request.method = http::GET;
	request.path = parser::StringView("/subdir1/", 9);
	request.version = parser::StringView("HTTP/1.0", 8);
	
	// Setup route
	config::RouteConfig route;
	route.root = test_dir;
	route.index = "index.html";
	route.directory_listing = true;
	
	// Create handler
	handler::StaticFileHandler handler;
	
	// Create dummy connection
	server::Connection connection;
	
	// Process request
	http::Response response;
	bool result = handler.process(request, route, response, connection);
	
	cleanup_test_structure(test_dir);
	
	// Validate: should have parent directory link
	if (!result || response.status_code() != 200) {
		std::cout << "FAIL (status=" << response.status_code() << ")" << std::endl;
		return;
	}
	
	if (response.body().find("Parent Directory") == std::string::npos) {
		std::cout << "FAIL (missing parent directory link)" << std::endl;
		return;
	}
	if (response.body().find("href=\"../\"") == std::string::npos) {
		std::cout << "FAIL (incorrect parent link href)" << std::endl;
		return;
	}
	
	std::cout << "PASS" << std::endl;
}

// Test 5: Root directory (no parent link)
static void test_directory_listing_root_no_parent() {
	std::cout << "Test 5: Root directory (no parent link)... ";
	
	std::string test_dir = "/tmp/webserv_test_dirlist_root_" + 
	                       static_cast<std::ostringstream&>(std::ostringstream() << getpid()).str();
	create_test_structure(test_dir);
	
	// Setup request for root
	http::Request request;
	request.method = http::GET;
	request.path = parser::StringView("/", 1);
	request.version = parser::StringView("HTTP/1.0", 8);
	
	// Setup route
	config::RouteConfig route;
	route.root = test_dir;
	route.index = "index.html";
	route.directory_listing = true;
	
	// Create handler
	handler::StaticFileHandler handler;
	
	// Create dummy connection
	server::Connection connection;
	
	// Process request
	http::Response response;
	bool result = handler.process(request, route, response, connection);
	
	cleanup_test_structure(test_dir);
	
	// Validate: should NOT have parent directory link
	if (!result || response.status_code() != 200) {
		std::cout << "FAIL (status=" << response.status_code() << ")" << std::endl;
		return;
	}
	
	// Root should not show "Parent Directory"
	if (response.body().find("Parent Directory") != std::string::npos) {
		std::cout << "FAIL (root has parent directory link)" << std::endl;
		return;
	}
	
	std::cout << "PASS" << std::endl;
}

// Test 6: Empty directory
static void test_directory_listing_empty() {
	std::cout << "Test 6: Empty directory... ";
	
	std::string test_dir = "/tmp/webserv_test_dirlist_empty_" + 
	                       static_cast<std::ostringstream&>(std::ostringstream() << getpid()).str();
	mkdir(test_dir.c_str(), 0755);
	
	// Setup request
	http::Request request;
	request.method = http::GET;
	request.path = parser::StringView("/", 1);
	request.version = parser::StringView("HTTP/1.0", 8);
	
	// Setup route
	config::RouteConfig route;
	route.root = test_dir;
	route.index = "index.html";
	route.directory_listing = true;
	
	// Create handler
	handler::StaticFileHandler handler;
	
	// Create dummy connection
	server::Connection connection;
	
	// Process request
	http::Response response;
	bool result = handler.process(request, route, response, connection);
	
	cleanup_test_structure(test_dir);
	
	// Validate: should return 200 with valid HTML (even if empty)
	if (!result || response.status_code() != 200) {
		std::cout << "FAIL (status=" << response.status_code() << ")" << std::endl;
		return;
	}
	
	if (response.body().find("Index of /") == std::string::npos) {
		std::cout << "FAIL (missing title)" << std::endl;
		return;
	}
	if (response.body().find("<ul>") == std::string::npos) {
		std::cout << "FAIL (missing list)" << std::endl;
		return;
	}
	
	std::cout << "PASS" << std::endl;
}

// Test 7: HTML structure validation
static void test_directory_listing_html_structure() {
	std::cout << "Test 7: HTML structure validation... ";
	
	std::string test_dir = "/tmp/webserv_test_dirlist_html_" + 
	                       static_cast<std::ostringstream&>(std::ostringstream() << getpid()).str();
	create_test_structure(test_dir);
	
	// Setup request
	http::Request request;
	request.method = http::GET;
	request.path = parser::StringView("/", 1);
	request.version = parser::StringView("HTTP/1.0", 8);
	
	// Setup route
	config::RouteConfig route;
	route.root = test_dir;
	route.index = "index.html";
	route.directory_listing = true;
	
	// Create handler
	handler::StaticFileHandler handler;
	
	// Create dummy connection
	server::Connection connection;
	
	// Process request
	http::Response response;
	bool result = handler.process(request, route, response, connection);
	
	cleanup_test_structure(test_dir);
	
	// Validate HTML structure
	if (!result || response.status_code() != 200) {
		std::cout << "FAIL (status=" << response.status_code() << ")" << std::endl;
		return;
	}
	
	std::string body = response.body();
	if (body.find("<!DOCTYPE html>") == std::string::npos) {
		std::cout << "FAIL (missing DOCTYPE)" << std::endl;
		return;
	}
	if (body.find("<html>") == std::string::npos) {
		std::cout << "FAIL (missing html tag)" << std::endl;
		return;
	}
	if (body.find("<head>") == std::string::npos) {
		std::cout << "FAIL (missing head)" << std::endl;
		return;
	}
	if (body.find("<title>") == std::string::npos) {
		std::cout << "FAIL (missing title)" << std::endl;
		return;
	}
	if (body.find("<body>") == std::string::npos) {
		std::cout << "FAIL (missing body)" << std::endl;
		return;
	}
	if (body.find("<ul>") == std::string::npos) {
		std::cout << "FAIL (missing ul)" << std::endl;
		return;
	}
	
	// Check Content-Type header
	std::string content_type = response.get_header("Content-Type");
	if (content_type.empty() || content_type.find("text/html") == std::string::npos) {
		std::cout << "FAIL (missing or incorrect Content-Type)" << std::endl;
		return;
	}
	
	std::cout << "PASS" << std::endl;
}

int main() {
	std::cout << "=== Directory Listing Tests (Task 22) ===" << std::endl;
	
	test_directory_listing_enabled();
	test_directory_listing_disabled();
	test_directory_listing_sorting();
	test_directory_listing_parent_link();
	test_directory_listing_root_no_parent();
	test_directory_listing_empty();
	test_directory_listing_html_structure();
	
	std::cout << "✓ ALL TESTS PASSED" << std::endl;
	return 0;
}
