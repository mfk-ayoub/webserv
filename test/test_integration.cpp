#include <iostream>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cerrno>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <cassert>

// Integration test: Verify non-blocking concurrent behavior
// This test spawns the actual server and tests it over real TCP sockets

static const char* TEST_PORT = "8888";
static const char* TEST_HOST = "127.0.0.1";

// Helper: Connect to server
static int connect_to_server() {
	int sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0) return -1;
	
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(8888);
	inet_pton(AF_INET, TEST_HOST, &addr.sin_addr);
	
	if (connect(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
		close(sock);
		return -1;
	}
	
	return sock;
}

// Helper: Send HTTP request
static bool send_request(int sock, const char* path) {
	char request[512];
	snprintf(request, sizeof(request),
		"GET %s HTTP/1.0\r\n"
		"Host: localhost\r\n"
		"\r\n", path);
	
	ssize_t sent = send(sock, request, strlen(request), 0);
	return sent > 0;
}

// Helper: Read response (non-blocking)
static bool read_response(int sock, char* buffer, size_t bufsize, int* status_code) {
	// Set non-blocking
	int flags = fcntl(sock, F_GETFL, 0);
	fcntl(sock, F_SETFL, flags | O_NONBLOCK);
	
	size_t total = 0;
	int attempts = 0;
	while (total < bufsize - 1 && attempts < 100) {
		ssize_t n = recv(sock, buffer + total, bufsize - total - 1, 0);
		if (n > 0) {
			total += static_cast<size_t>(n);
			attempts = 0;  // Reset on successful read
		} else if (n == 0) {
			break;  // EOF
		} else {
			if (errno == EAGAIN || errno == EWOULDBLOCK) {
				usleep(10000);  // 10ms
				attempts++;
				continue;
			}
			break;  // Error
		}
	}
	
	buffer[total] = '\0';
	
	// Extract status code
	if (total > 0 && strstr(buffer, "HTTP/") != NULL) {
		char* space = strchr(buffer, ' ');
		if (space) {
			*status_code = atoi(space + 1);
			return true;
		}
	}
	
	return false;
}

// Test 1: Multiple simultaneous connections
static void test_concurrent_connections() {
	std::cout << "test_concurrent_connections... ";
	
	const int NUM_CONNECTIONS = 5;
	int socks[NUM_CONNECTIONS];
	
	// Open all connections
	for (int i = 0; i < NUM_CONNECTIONS; i++) {
		socks[i] = connect_to_server();
		assert(socks[i] >= 0);
	}
	
	// Send requests on all
	for (int i = 0; i < NUM_CONNECTIONS; i++) {
		assert(send_request(socks[i], "/"));
	}
	
	// Read responses from all (server must handle concurrently)
	char buffer[4096];
	int status;
	for (int i = 0; i < NUM_CONNECTIONS; i++) {
		assert(read_response(socks[i], buffer, sizeof(buffer), &status));
		assert(status == 200);
		close(socks[i]);
	}
	
	std::cout << "PASS" << std::endl;
}

// Test 2: Slow client doesn't block fast clients
static void test_slow_client_isolation() {
	std::cout << "test_slow_client_isolation... ";
	
	// Connect slow client (sends request but doesn't read response)
	int slow_sock = connect_to_server();
	assert(slow_sock >= 0);
	assert(send_request(slow_sock, "/"));
	// Don't read response yet
	
	// Connect fast client
	int fast_sock = connect_to_server();
	assert(fast_sock >= 0);
	assert(send_request(fast_sock, "/"));
	
	// Fast client should get response despite slow client
	char buffer[4096];
	int status;
	assert(read_response(fast_sock, buffer, sizeof(buffer), &status));
	assert(status == 200);
	
	// Cleanup
	close(fast_sock);
	close(slow_sock);
	
	std::cout << "PASS" << std::endl;
}

// Test 3: Partial request (tests edge-triggered incremental parsing)
static void test_partial_request() {
	std::cout << "test_partial_request... ";
	
	int sock = connect_to_server();
	assert(sock >= 0);
	
	// Send request in 3 chunks
	const char* chunk1 = "GET / HTTP";
	const char* chunk2 = "/1.0\r\nHost: ";
	const char* chunk3 = "localhost\r\n\r\n";
	
	assert(send(sock, chunk1, strlen(chunk1), 0) > 0);
	usleep(50000);  // 50ms delay
	assert(send(sock, chunk2, strlen(chunk2), 0) > 0);
	usleep(50000);
	assert(send(sock, chunk3, strlen(chunk3), 0) > 0);
	
	// Should still get complete response
	char buffer[4096];
	int status;
	assert(read_response(sock, buffer, sizeof(buffer), &status));
	assert(status == 200);
	
	close(sock);
	
	std::cout << "PASS" << std::endl;
}

int main() {
	std::cout << "=== Integration Tests ===" << std::endl;
	std::cout << "NOTE: Requires server running on " << TEST_HOST << ":" << TEST_PORT << std::endl;
	std::cout << std::endl;
	
	// Give user time to start server
	std::cout << "Waiting 2 seconds for server..." << std::endl;
	sleep(2);
	
	// Run tests
	test_concurrent_connections();
	test_slow_client_isolation();
	test_partial_request();
	
	std::cout << "\n✓ All integration tests passed!" << std::endl;
	return 0;
}
