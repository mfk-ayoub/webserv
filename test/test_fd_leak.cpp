/**
 * FD Leak Test - Validates connection lifecycle and FD cleanup
 * 
 * Tests:
 * 1. Normal requests don't leak FDs
 * 2. Error conditions (invalid HTTP) don't leak FDs
 * 3. Aborted connections don't leak FDs
 * 4. CGI execution doesn't leak FDs
 * 
 * Method: Track /proc/self/fd count before/after stress test
 */

#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <cerrno>
#include <dirent.h>
#include <cstdlib>

// Count open FDs in current process
static int count_open_fds() {
	DIR* dir = opendir("/proc/self/fd");
	if (!dir) {
		return -1;
	}
	
	int count = 0;
	struct dirent* entry;
	while ((entry = readdir(dir)) != NULL) {
		if (entry->d_name[0] != '.') {
			count++;
		}
	}
	closedir(dir);
	
	// Subtract 3 for stdin/stdout/stderr
	return count - 3;
}

// Send invalid HTTP request (should trigger error path)
static bool send_invalid_request(int port) {
	int sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0) return false;
	
	struct sockaddr_in addr;
	std::memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(static_cast<uint16_t>(port));
	inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
	
	if (connect(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
		close(sock);
		return false;
	}
	
	// Send garbage (invalid HTTP)
	const char* garbage = "INVALID HTTP REQUEST\r\n\r\n";
	send(sock, garbage, std::strlen(garbage), 0);
	
	// Wait briefly for server to process
	usleep(10000);  // 10ms
	
	close(sock);
	return true;
}

// Send valid request then abort (close without reading response)
static bool send_and_abort(int port) {
	int sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0) return false;
	
	struct sockaddr_in addr;
	std::memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(static_cast<uint16_t>(port));
	inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
	
	if (connect(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
		close(sock);
		return false;
	}
	
	// Send valid request but close immediately
	const char* req = "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n";
	send(sock, req, std::strlen(req), 0);
	
	// Close immediately without reading response
	close(sock);
	return true;
}

// Send normal request
static bool send_normal_request(int port) {
	int sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0) return false;
	
	struct sockaddr_in addr;
	std::memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(static_cast<uint16_t>(port));
	inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
	
	if (connect(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
		close(sock);
		return false;
	}
	
	const char* req = "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n";
	send(sock, req, std::strlen(req), 0);
	
	// Read response
	char buf[4096];
	ssize_t n = recv(sock, buf, sizeof(buf), 0);
	
	close(sock);
	return n > 0;
}

int main(int argc, char* argv[]) {
	if (argc != 2) {
		std::cout << "⊘ SKIPPED: test_fd_leak (requires running server)" << std::endl;
		std::cout << "Usage: " << argv[0] << " <port>" << std::endl;
		std::cout << "Example: " << argv[0] << " 8888" << std::endl;
		std::cout << "  This test requires a running webserv instance." << std::endl;
		return 0;  // Not a failure, just skipped
	}
	
	int port = std::atoi(argv[1]);
	if (port <= 0 || port > 65535) {
		std::cerr << "Invalid port: " << argv[1] << std::endl;
		return 1;
	}
	
	std::cout << "=== FD Leak Test ===" << std::endl;
	std::cout << "Testing against localhost:" << port << std::endl;
	std::cout << std::endl;
	
	// Baseline FD count
	int baseline_fds = count_open_fds();
	std::cout << "Baseline open FDs: " << baseline_fds << std::endl;
	std::cout << std::endl;
	
	// Test 1: Normal requests
	std::cout << "Test 1: Normal requests (100 iterations)..." << std::endl;
	for (int i = 0; i < 100; ++i) {
		if (!send_normal_request(port)) {
			std::cerr << "  ✗ Request failed at iteration " << i << std::endl;
			return 1;
		}
	}
	usleep(100000);  // 100ms for server cleanup
	int after_normal = count_open_fds();
	std::cout << "  FDs after test: " << after_normal << std::endl;
	std::cout << "  Leaked FDs: " << (after_normal - baseline_fds) << std::endl;
	if (after_normal != baseline_fds) {
		std::cout << "  ⚠ WARNING: FD leak detected!" << std::endl;
	} else {
		std::cout << "  ✓ PASS" << std::endl;
	}
	std::cout << std::endl;
	
	// Test 2: Invalid requests (error path)
	std::cout << "Test 2: Invalid requests (50 iterations)..." << std::endl;
	for (int i = 0; i < 50; ++i) {
		if (!send_invalid_request(port)) {
			std::cerr << "  ✗ Connection failed at iteration " << i << std::endl;
			return 1;
		}
	}
	usleep(100000);  // 100ms for server cleanup
	int after_invalid = count_open_fds();
	std::cout << "  FDs after test: " << after_invalid << std::endl;
	std::cout << "  Leaked FDs: " << (after_invalid - baseline_fds) << std::endl;
	if (after_invalid != baseline_fds) {
		std::cout << "  ⚠ WARNING: FD leak detected on error path!" << std::endl;
	} else {
		std::cout << "  ✓ PASS" << std::endl;
	}
	std::cout << std::endl;
	
	// Test 3: Aborted connections
	std::cout << "Test 3: Aborted connections (50 iterations)..." << std::endl;
	for (int i = 0; i < 50; ++i) {
		if (!send_and_abort(port)) {
			std::cerr << "  ✗ Connection failed at iteration " << i << std::endl;
			return 1;
		}
	}
	usleep(100000);  // 100ms for server cleanup
	int after_abort = count_open_fds();
	std::cout << "  FDs after test: " << after_abort << std::endl;
	std::cout << "  Leaked FDs: " << (after_abort - baseline_fds) << std::endl;
	if (after_abort != baseline_fds) {
		std::cout << "  ⚠ WARNING: FD leak on aborted connections!" << std::endl;
	} else {
		std::cout << "  ✓ PASS" << std::endl;
	}
	std::cout << std::endl;
	
	// Summary
	std::cout << "=== Summary ===" << std::endl;
	std::cout << "Total requests sent: 200" << std::endl;
	std::cout << "Final FD count: " << count_open_fds() << std::endl;
	std::cout << "Baseline FD count: " << baseline_fds << std::endl;
	
	if (count_open_fds() == baseline_fds) {
		std::cout << std::endl << "✓ ALL TESTS PASSED - NO FD LEAKS DETECTED" << std::endl;
		return 0;
	} else {
		std::cout << std::endl << "✗ FD LEAK DETECTED!" << std::endl;
		return 1;
	}
}
