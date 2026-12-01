// CGI Concurrent I/O Test
// Tests that server can handle CGI scripts that produce output
// while server is still writing request body (prevents deadlock)

#include <iostream>
#include <fstream>
#include <string>
#include <sstream>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static int g_port = 8080;  // Default port, set from command line

static int connect_to_server(int port) {
	int sockfd = socket(AF_INET, SOCK_STREAM, 0);
	if (sockfd < 0) return -1;
	
	struct sockaddr_in addr;
	std::memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(static_cast<uint16_t>(port));
	inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
	
	if (connect(sockfd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
		close(sockfd);
		return -1;
	}
	
	return sockfd;
}

static bool send_all(int fd, const std::string& data) {
	size_t total = 0;
	while (total < data.size()) {
		ssize_t n = send(fd, data.c_str() + total, data.size() - total, 0);
		if (n <= 0) return false;
		total += static_cast<size_t>(n);
	}
	return true;
}

static std::string recv_response(int fd) {
	std::string response;
	char buffer[4096];
	while (true) {
		ssize_t n = recv(fd, buffer, sizeof(buffer), 0);
		if (n <= 0) break;
		response.append(buffer, static_cast<size_t>(n));
	}
	return response;
}

static bool test_large_body_cgi() {
	std::cout << "Test: Large request body to CGI (100KB)" << std::endl;
	
	// Create CGI script that:
	// 1. Immediately writes headers + some body
	// 2. Then reads stdin (request body)
	// 3. Writes more body based on stdin
	//
	// This tests concurrent I/O: server writes stdin while reading stdout
	
	std::string script_path = "test/cgi-bin/test_concurrent_cgi.py";
	std::ofstream script(script_path.c_str());
	script << "#!/usr/bin/env python3\n"
	       << "import sys\n"
	       << "print('Content-Type: text/plain')\n"
	       << "print('Status: 200 OK')\n"
	       << "print()\n"
	       << "print('Starting to read input...')\n"
	       << "sys.stdout.flush()\n"  // Force output before reading input
	       << "data = sys.stdin.read()\n"
	       << "print('Received', len(data), 'bytes')\n"
	       << "print('First 50 chars:', data[:50])\n";
	script.close();
	
	// Make executable
	if (chmod(script_path.c_str(), 0755) != 0) {
		std::cerr << "  Failed to chmod script" << std::endl;
		return false;
	}
	
	// Create large request body (100KB of 'A's)
	std::string body(100 * 1024, 'A');
	
	// Build request
	std::ostringstream request;
	request << "POST /cgi-bin/test_concurrent_cgi.py HTTP/1.0\r\n"
	        << "Host: localhost\r\n"
	        << "Content-Length: " << body.size() << "\r\n"
	        << "Content-Type: text/plain\r\n"
	        << "\r\n"
	        << body;
	
	// Send request
	int fd = connect_to_server(g_port);
	if (fd < 0) {
		std::cerr << "  Failed to connect" << std::endl;
		unlink(script_path.c_str());
		return false;
	}
	
	if (!send_all(fd, request.str())) {
		std::cerr << "  Failed to send request" << std::endl;
		close(fd);
		unlink(script_path.c_str());
		return false;
	}
	
	// Receive response
	std::string response = recv_response(fd);
	close(fd);
	
	// Cleanup
	unlink(script_path.c_str());
	
	// Verify response
	if (response.find("200 OK") == std::string::npos) {
		std::cerr << "  Missing 200 OK in response" << std::endl;
		return false;
	}
	
	if (response.find("Starting to read input") == std::string::npos) {
		std::cerr << "  Missing early output from script" << std::endl;
		return false;
	}
	
	if (response.find("Received 102400 bytes") == std::string::npos) {
		std::cerr << "  Script didn't receive full body" << std::endl;
		std::cerr << "  Response snippet: " << response.substr(0, 500) << std::endl;
		return false;
	}
	
	std::cout << "  ✓ PASS - Concurrent I/O handled correctly" << std::endl;
	return true;
}

static bool test_fast_cgi_output() {
	std::cout << "Test: CGI produces output before reading stdin" << std::endl;
	
	// Create script that writes 200KB immediately, then ignores stdin
	// This stresses the "read stdout while writing stdin" path
	
	std::string script_path = "test/cgi-bin/test_fast_output.py";
	std::ofstream script(script_path.c_str());
	script << "#!/usr/bin/env python3\n"
	       << "import sys\n"
	       << "print('Content-Type: text/plain')\n"
	       << "print('Status: 200 OK')\n"
	       << "print()\n"
	       << "# Write 200KB immediately\n"
	       << "for i in range(200):\n"
	       << "    print('X' * 1024)\n"
	       << "sys.stdout.flush()\n"
	       << "# Now ignore stdin (don't read it)\n";
	script.close();
	
	chmod(script_path.c_str(), 0755);
	
	// Create large request body
	std::string body(50 * 1024, 'B');
	
	std::ostringstream request;
	request << "POST /cgi-bin/test_fast_output.py HTTP/1.0\r\n"
	        << "Host: localhost\r\n"
	        << "Content-Length: " << body.size() << "\r\n"
	        << "\r\n"
	        << body;
	
	int fd = connect_to_server(g_port);
	if (fd < 0) {
		std::cerr << "  Failed to connect" << std::endl;
		unlink(script_path.c_str());
		return false;
	}
	
	if (!send_all(fd, request.str())) {
		std::cerr << "  Failed to send request" << std::endl;
		close(fd);
		unlink(script_path.c_str());
		return false;
	}
	
	// Receive response
	std::string response = recv_response(fd);
	close(fd);
	
	unlink(script_path.c_str());
	
	// Verify large output received
	if (response.find("200 OK") == std::string::npos) {
		std::cerr << "  Missing 200 OK" << std::endl;
		return false;
	}
	
	// Should have ~200KB of X's in body
	size_t x_count = 0;
	for (size_t i = 0; i < response.size(); i++) {
		if (response[i] == 'X') x_count++;
	}
	
	if (x_count < 150 * 1024) { // Allow some loss
		std::cerr << "  Expected ~200KB output, got " << x_count << " bytes" << std::endl;
		return false;
	}
	
	std::cout << "  ✓ PASS - Fast output handled without deadlock" << std::endl;
	return true;
}

static bool test_slow_script() {
	std::cout << "Test: Slow CGI script (processes input slowly)" << std::endl;
	
	std::string script_path = "test/cgi-bin/test_slow_cgi.py";
	std::ofstream script(script_path.c_str());
	script << "#!/usr/bin/env python3\n"
	       << "import sys, time\n"
	       << "print('Content-Type: text/plain')\n"
	       << "print('Status: 200 OK')\n"
	       << "print()\n"
	       << "print('Reading input slowly...')\n"
	       << "sys.stdout.flush()\n"
	       << "# Read in small chunks with delays\n"
	       << "total = 0\n"
	       << "while True:\n"
	       << "    chunk = sys.stdin.read(1024)\n"
	       << "    if not chunk: break\n"
	       << "    total += len(chunk)\n"
	       << "    time.sleep(0.01)  # 10ms delay per chunk\n"
	       << "print('Total received:', total)\n";
	script.close();
	
	chmod(script_path.c_str(), 0755);
	
	std::string body(50 * 1024, 'C');
	
	std::ostringstream request;
	request << "POST /cgi-bin/test_slow_cgi.py HTTP/1.0\r\n"
	        << "Host: localhost\r\n"
	        << "Content-Length: " << body.size() << "\r\n"
	        << "\r\n"
	        << body;
	
	int fd = connect_to_server(g_port);
	if (fd < 0) {
		std::cerr << "  Failed to connect" << std::endl;
		unlink(script_path.c_str());
		return false;
	}
	
	if (!send_all(fd, request.str())) {
		std::cerr << "  Failed to send request" << std::endl;
		close(fd);
		unlink(script_path.c_str());
		return false;
	}
	
	std::string response = recv_response(fd);
	close(fd);
	
	unlink(script_path.c_str());
	
	if (response.find("200 OK") == std::string::npos) {
		std::cerr << "  Missing 200 OK" << std::endl;
		return false;
	}
	
	if (response.find("Total received: 51200") == std::string::npos) {
		std::cerr << "  Script didn't receive full body" << std::endl;
		return false;
	}
	
	std::cout << "  ✓ PASS - Slow script handled correctly" << std::endl;
	return true;
}

int main(int argc, char** argv) {
	if (argc != 2) {
		std::cout << "⊘ SKIPPED: test_cgi_concurrent_io (requires running server)" << std::endl;
		std::cout << "Usage: " << argv[0] << " <port>" << std::endl;
		std::cout << "  This test requires a running webserv instance with CGI enabled." << std::endl;
		return 0;  // Not a failure, just skipped
	}
	
	g_port = std::atoi(argv[1]);
	
	std::cout << "=== CGI Concurrent I/O Test ===" << std::endl;
	std::cout << "Testing against localhost:" << g_port << std::endl;
	std::cout << std::endl;
	
	// Note: These tests require cgi-bin to be configured in server
	// and Python3 to be available
	
	bool all_pass = true;
	
	all_pass &= test_large_body_cgi();
	std::cout << std::endl;
	
	all_pass &= test_fast_cgi_output();
	std::cout << std::endl;
	
	all_pass &= test_slow_script();
	std::cout << std::endl;
	
	if (all_pass) {
		std::cout << "✓ ALL TESTS PASSED" << std::endl;
		return 0;
	} else {
		std::cout << "✗ SOME TESTS FAILED" << std::endl;
		return 1;
	}
}
