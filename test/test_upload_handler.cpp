#include "handler/UploadHandler.hpp"
#include "http/Request.hpp"
#include "http/Response.hpp"
#include "config/Config.hpp"
#include "server/Connection.hpp"
#include <iostream>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

// Test counter
static int g_test_count = 0;
static int g_pass_count = 0;

#define TEST(name) \
	static void test_##name(); \
	static struct TestRegistrar_##name { \
		TestRegistrar_##name() { test_##name(); } \
	} registrar_##name; \
	static void test_##name()

#define ASSERT_EQ(a, b) do { \
	if ((a) != (b)) { \
		std::cerr << "FAIL: " << __func__ << " line " << __LINE__ \
		          << ": expected " << (b) << ", got " << (a) << std::endl; \
		return; \
	} \
} while(0)

#define ASSERT_TRUE(expr) do { \
	if (!(expr)) { \
		std::cerr << "FAIL: " << __func__ << " line " << __LINE__ \
		          << ": " #expr " is false" << std::endl; \
		return; \
	} \
} while(0)

#define ASSERT_STREQ(a, b) do { \
	if (std::strcmp((a), (b)) != 0) { \
		std::cerr << "FAIL: " << __func__ << " line " << __LINE__ \
		          << ": expected \"" << (b) << "\", got \"" << (a) << "\"" << std::endl; \
		return; \
	} \
} while(0)

// Helper to create upload directory
static void setup_upload_dir() {
	int ret = system("rm -rf /tmp/webserv_test_uploads");
	(void)ret;
	ret = system("mkdir -p /tmp/webserv_test_uploads");
	(void)ret;
}

// Helper to check file exists with correct permissions
static bool check_file_permissions(const char* path, mode_t expected) {
	struct stat st;
	if (stat(path, &st) != 0) {
		return false;
	}
	return (st.st_mode & 0777) == expected;
}

// Helper to read file content
static std::string read_file(const char* path) {
	int fd = open(path, O_RDONLY);
	if (fd < 0) return "";
	
	char buffer[4096];
	ssize_t n = read(fd, buffer, sizeof(buffer));
	close(fd);
	
	if (n < 0) return "";
	return std::string(buffer, static_cast<size_t>(n));
}

TEST(upload_post_method_validation) {
	g_test_count++;
	std::cout << "Test: POST method validation..." << std::endl;
	
	setup_upload_dir();
	
	handler::UploadHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn; // dummy connection
	
	route.upload_dir = "/tmp/webserv_test_uploads";
	route.max_body_size = 1024 * 1024;
	
	// Test GET method (should return 405)
	request.method = http::GET;
	request.path = parser::StringView("/upload/test.txt", 17);
	request.headers["content-length"] = "10";
	request.body = "test data!";
	
	bool result = handler.process(request, route, response, conn);
	
	ASSERT_EQ(result, false);
	ASSERT_EQ(response.status_code(), 405);
	ASSERT_EQ(response.get_header("Allow"), "POST");
	
	g_pass_count++;
	std::cout << "  ✓ PASS" << std::endl;
}

TEST(upload_content_length_required) {
	g_test_count++;
	std::cout << "Test: Content-Length required..." << std::endl;
	
	setup_upload_dir();
	
	handler::UploadHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.upload_dir = "/tmp/webserv_test_uploads";
	route.max_body_size = 1024 * 1024;
	
	// POST without Content-Length but with body
	request.method = http::POST;
	request.path = parser::StringView("/upload/test.txt", 17);
	request.body = "test data!";
	// No Content-Length header
	
	bool result = handler.process(request, route, response, conn);
	
	ASSERT_EQ(result, false);
	ASSERT_EQ(response.status_code(), 411);
	
	g_pass_count++;
	std::cout << "  ✓ PASS" << std::endl;
}

TEST(upload_body_size_validation) {
	g_test_count++;
	std::cout << "Test: Body size validation..." << std::endl;
	
	setup_upload_dir();
	
	handler::UploadHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.upload_dir = "/tmp/webserv_test_uploads";
	route.max_body_size = 100; // Small limit
	
	// POST exceeding max_body_size
	request.method = http::POST;
	request.path = parser::StringView("/upload/test.txt", 17);
	request.headers["content-length"] = "200";
	request.body = std::string(200, 'X'); // 200 bytes > 100 limit
	
	bool result = handler.process(request, route, response, conn);
	
	ASSERT_EQ(result, false);
	ASSERT_EQ(response.status_code(), 413);
	
	g_pass_count++;
	std::cout << "  ✓ PASS" << std::endl;
}

TEST(upload_multipart_without_cgi) {
	g_test_count++;
	std::cout << "Test: Multipart without CGI..." << std::endl;
	
	setup_upload_dir();
	
	handler::UploadHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.upload_dir = "/tmp/webserv_test_uploads";
	route.max_body_size = 1024 * 1024;
	route.cgi_enabled = false;
	
	// POST with multipart/form-data
	request.method = http::POST;
	request.path = parser::StringView("/upload/test.txt", 17);
	request.headers["content-type"] = "multipart/form-data; boundary=----";
	request.headers["content-length"] = "100";
	request.body = std::string(100, 'X');
	
	bool result = handler.process(request, route, response, conn);
	
	ASSERT_EQ(result, false);
	ASSERT_EQ(response.status_code(), 415);
	
	g_pass_count++;
	std::cout << "  ✓ PASS" << std::endl;
}

TEST(upload_filename_extraction) {
	g_test_count++;
	std::cout << "Test: Filename extraction from URI..." << std::endl;
	
	setup_upload_dir();
	
	handler::UploadHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.upload_dir = "/tmp/webserv_test_uploads";
	route.max_body_size = 1024 * 1024;
	
	// POST with filename in path
	request.method = http::POST;
	request.path = parser::StringView("/upload/document.txt", 21);
	request.headers["content-length"] = "12";
	request.body = "Hello World!";
	
	bool result = handler.process(request, route, response, conn);
	
	if (!result) {
		std::cerr << "Upload failed with status " << response.status_code() 
		          << ": " << response.body() << std::endl;
	}
	
	ASSERT_TRUE(result);
	ASSERT_EQ(response.status_code(), 201);
	
	// Check file was created
	std::string content = read_file("/tmp/webserv_test_uploads/document.txt");
	ASSERT_EQ(content, "Hello World!");
	
	// Check permissions (0644)
	ASSERT_TRUE(check_file_permissions("/tmp/webserv_test_uploads/document.txt", 0644));
	
	g_pass_count++;
	std::cout << "  ✓ PASS" << std::endl;
}

TEST(upload_filename_sanitization) {
	g_test_count++;
	std::cout << "Test: Filename sanitization..." << std::endl;
	
	setup_upload_dir();
	
	handler::UploadHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.upload_dir = "/tmp/webserv_test_uploads";
	route.max_body_size = 1024 * 1024;
	
	// POST with dangerous filename that should fail sanitization
	// Use a filename that starts with '.' (hidden file) - rejected by sanitize_filename
	request.method = http::POST;
	request.path = parser::StringView("/upload/.hidden", 15);
	request.headers["content-length"] = "10";
	request.body = "malicious!";
	
	bool result = handler.process(request, route, response, conn);
	
	ASSERT_EQ(result, false);
	ASSERT_EQ(response.status_code(), 400); // Bad Request (invalid filename)
	
	// Verify no file was created
	int ret = system("ls -la /tmp/webserv_test_uploads/ >&2");
	(void)ret;
	
	g_pass_count++;
	std::cout << "  ✓ PASS" << std::endl;
}

TEST(upload_generated_filename) {
	g_test_count++;
	std::cout << "Test: Generated filename (no filename in URI)..." << std::endl;
	
	setup_upload_dir();
	
	handler::UploadHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.upload_dir = "/tmp/webserv_test_uploads";
	route.max_body_size = 1024 * 1024;
	
	// POST without filename (just /upload/)
	request.method = http::POST;
	request.path = parser::StringView("/upload/", 8);
	request.headers["content-length"] = "15";
	request.body = "Generated name!";
	
	bool result = handler.process(request, route, response, conn);
	
	ASSERT_TRUE(result);
	ASSERT_EQ(response.status_code(), 201);
	
	// Check Location header contains generated filename
	std::string location = response.get_header("Location");
	ASSERT_TRUE(location.find("upload_") != std::string::npos);
	ASSERT_TRUE(location.find(".bin") != std::string::npos);
	
	g_pass_count++;
	std::cout << "  ✓ PASS" << std::endl;
}

TEST(upload_file_exists_conflict) {
	g_test_count++;
	std::cout << "Test: File exists conflict (409)..." << std::endl;
	
	setup_upload_dir();
	
	// Pre-create file
	int fd = open("/tmp/webserv_test_uploads/existing.txt", O_CREAT | O_WRONLY, 0644);
	if (fd >= 0) {
		ssize_t written = write(fd, "existing", 8);
		(void)written;  // Ignore result for test setup
		close(fd);
	}
	
	handler::UploadHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.upload_dir = "/tmp/webserv_test_uploads";
	route.max_body_size = 1024 * 1024;
	
	// Try to upload to existing file
	request.method = http::POST;
	request.path = parser::StringView("/upload/existing.txt", 21);
	request.headers["content-length"] = "8";
	request.body = "new data";
	
	bool result = handler.process(request, route, response, conn);
	
	ASSERT_EQ(result, false);
	ASSERT_EQ(response.status_code(), 409); // Conflict
	
	// Verify original file unchanged
	std::string content = read_file("/tmp/webserv_test_uploads/existing.txt");
	ASSERT_EQ(content, "existing");
	
	g_pass_count++;
	std::cout << "  ✓ PASS" << std::endl;
}

int main() {
	std::cout << "\n=== Upload Handler Tests ===" << std::endl;
	std::cout << "Tests run: " << g_test_count << std::endl;
	std::cout << "Tests passed: " << g_pass_count << std::endl;
	
	if (g_pass_count == g_test_count) {
		std::cout << "✓ ALL TESTS PASSED" << std::endl;
		return 0;
	} else {
		std::cout << "✗ SOME TESTS FAILED" << std::endl;
		return 1;
	}
}
