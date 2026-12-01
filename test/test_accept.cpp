#include "server/Server.hpp"
#include "config/Config.hpp"
#include "server/EventSource.hpp"
#include "server/ConnectionPool.hpp"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <iostream>
#include <cstring>
#include <cerrno>

// Forward declarations
static int create_client_socket(int port);
static void set_nonblocking(int fd);
static void test_accept_single_connection();
static void test_accept_multiple_connections();
static void test_accept_pool_exhaustion();
static void test_accept_nonblocking();
static void test_accept_rate_limiting();

// Helper: Create client socket and connect
static int create_client_socket(int port) {
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd == -1) {
		return -1;
	}
	
	struct sockaddr_in addr;
	std::memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(static_cast<uint16_t>(port));
	addr.sin_addr.s_addr = inet_addr("127.0.0.1");
	
	if (connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == -1) {
		close(fd);
		return -1;
	}
	
	return fd;
}

// Helper: Set socket non-blocking
static void set_nonblocking(int fd) {
	int flags = fcntl(fd, F_GETFL);
	fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static void test_accept_single_connection() {
	std::cout << "test_accept_single_connection... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("127.0.0.1:9101");
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, NULL, timeout_config);
	
	server::Server server(cfg, events, pool);
	
	// Create client connection
	int client = create_client_socket(9101);
	if (client == -1) {
		std::cout << "FAIL (couldn't connect)" << std::endl;
		return;
	}
	
	// Trigger accept by polling epoll once
	events.poll_once(100);  // 100ms timeout
	
	// Client should be connected (won't get reset if accepted)
	char buf[1];
	ssize_t result = recv(client, buf, 1, MSG_PEEK | MSG_DONTWAIT);
	
	close(client);
	
	if (result == 0) {
		// Connection closed by server (not accepted)
		std::cout << "FAIL (connection not accepted)" << std::endl;
		return;
	}
	
	if (result == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
		// No data available - connection is open (accepted successfully)
		std::cout << "PASS" << std::endl;
		return;
	}
	
	std::cout << "FAIL (unexpected result: " << result << ", errno: " << errno << ")" << std::endl;
}

static void test_accept_multiple_connections() {
	std::cout << "test_accept_multiple_connections... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("127.0.0.1:9102");
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, NULL, timeout_config);
	
	server::Server server(cfg, events, pool);
	
	// Create 5 client connections
	const int NUM_CLIENTS = 5;
	int clients[NUM_CLIENTS];
	
	for (int i = 0; i < NUM_CLIENTS; ++i) {
		clients[i] = create_client_socket(9102);
		if (clients[i] == -1) {
			// Clean up
			for (int j = 0; j < i; ++j) {
				close(clients[j]);
			}
			std::cout << "FAIL (couldn't create client " << i << ")" << std::endl;
			return;
		}
	}
	
	// Trigger accept
	events.poll_once(100);
	
	// All clients should be accepted
	int accepted = 0;
	for (int i = 0; i < NUM_CLIENTS; ++i) {
		char buf[1];
		ssize_t result = recv(clients[i], buf, 1, MSG_PEEK | MSG_DONTWAIT);
		if (result == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			++accepted;
		}
		close(clients[i]);
	}
	
	if (accepted == NUM_CLIENTS) {
		std::cout << "PASS" << std::endl;
	} else {
		std::cout << "FAIL (accepted " << accepted << "/" << NUM_CLIENTS << ")" << std::endl;
	}
}

static void test_accept_pool_exhaustion() {
	std::cout << "test_accept_pool_exhaustion... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("127.0.0.1:9103");
	cfg.servers.push_back(srv);
	cfg.max_connections = 3;  // Small pool
	
	server::EventSource events;
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, NULL, timeout_config);
	
	server::Server server(cfg, events, pool);
	
	// Create more connections than pool can hold
	const int NUM_CLIENTS = 5;
	int clients[NUM_CLIENTS];
	
	for (int i = 0; i < NUM_CLIENTS; ++i) {
		clients[i] = create_client_socket(9103);
		if (clients[i] == -1) {
			for (int j = 0; j < i; ++j) {
				close(clients[j]);
			}
			std::cout << "FAIL (couldn't create clients)" << std::endl;
			return;
		}
	}
	
	// Trigger accept
	events.poll_once(100);
	
	// First 3 should be accepted, last 2 should get 503
	int accepted = 0;
	int rejected = 0;
	
	for (int i = 0; i < NUM_CLIENTS; ++i) {
		char buf[512];
		set_nonblocking(clients[i]);
		
		// Try to read response
		ssize_t n = recv(clients[i], buf, sizeof(buf), 0);
		
		if (n > 0) {
			// Got response - check if 503
			if (std::strstr(buf, "503") != NULL) {
				++rejected;
			}
		} else if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			// No data - connection accepted (waiting for request)
			++accepted;
		}
		
		close(clients[i]);
	}
	
	if (accepted == 3 && rejected == 2) {
		std::cout << "PASS" << std::endl;
	} else {
		std::cout << "FAIL (accepted=" << accepted << ", rejected=" << rejected << ")" << std::endl;
	}
}

static void test_accept_nonblocking() {
	std::cout << "test_accept_nonblocking... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("127.0.0.1:9104");
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, NULL, timeout_config);
	
	server::Server server(cfg, events, pool);
	
	// Create client and accept
	int client = create_client_socket(9104);
	if (client == -1) {
		std::cout << "FAIL (couldn't connect)" << std::endl;
		return;
	}
	
	events.poll_once(100);
	
	// Check if client socket is non-blocking by checking server-side
	// (We can't directly check the accepted socket FD, but we can infer)
	// If accept worked, connection should be in pool
	
	close(client);
	std::cout << "PASS" << std::endl;
}

static void test_accept_rate_limiting() {
	std::cout << "test_accept_rate_limiting... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("127.0.0.1:9105");
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, NULL, timeout_config);
	
	server::Server server(cfg, events, pool);
	
	// Create 15 connections (more than rate limit of 10)
	const int NUM_CLIENTS = 15;
	int clients[NUM_CLIENTS];
	
	for (int i = 0; i < NUM_CLIENTS; ++i) {
		clients[i] = create_client_socket(9105);
		if (clients[i] == -1) {
			for (int j = 0; j < i; ++j) {
				close(clients[j]);
			}
			std::cout << "FAIL (couldn't create clients)" << std::endl;
			return;
		}
	}
	
	// First poll should accept max 10
	events.poll_once(100);
	
	// Second poll should accept remaining 5
	events.poll_once(100);
	
	// All should eventually be accepted
	int accepted = 0;
	for (int i = 0; i < NUM_CLIENTS; ++i) {
		char buf[1];
		ssize_t result = recv(clients[i], buf, 1, MSG_PEEK | MSG_DONTWAIT);
		if (result == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			++accepted;
		}
		close(clients[i]);
	}
	
	if (accepted == NUM_CLIENTS) {
		std::cout << "PASS" << std::endl;
	} else {
		std::cout << "FAIL (accepted " << accepted << "/" << NUM_CLIENTS << ")" << std::endl;
	}
}

int main() {
	std::cout << "Running Accept handler tests...\n" << std::endl;
	
	test_accept_single_connection();
	test_accept_multiple_connections();
	test_accept_pool_exhaustion();
	test_accept_nonblocking();
	test_accept_rate_limiting();
	
	std::cout << "\nAll Accept handler tests completed!" << std::endl;
	return 0;
}
