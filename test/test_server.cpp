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

// Forward declarations
static bool is_nonblocking(int fd);
static bool has_cloexec(int fd);
static bool is_listening(int fd);
static int get_socket_port(int fd);
static void test_single_ipv4_address();
static void test_multiple_addresses();
static void test_ipv6_address();
static void test_wildcard_address();
static void test_invalid_address_format();
static void test_invalid_ipv6_format();
static void test_port_already_in_use();
static void test_so_reuseaddr();
static void test_no_listen_addresses();

// Test helper: Check if FD is non-blocking
static bool is_nonblocking(int fd) {
	int flags = fcntl(fd, F_GETFL);
	return flags != -1 && (flags & O_NONBLOCK);
}

// Test helper: Check if FD has CLOEXEC
static bool has_cloexec(int fd) {
	int flags = fcntl(fd, F_GETFD);
	return flags != -1 && (flags & FD_CLOEXEC);
}

// Test helper: Check if socket is listening
static bool is_listening(int fd) {
	int opt = 0;
	socklen_t optlen = sizeof(opt);
	if (getsockopt(fd, SOL_SOCKET, SO_ACCEPTCONN, &opt, &optlen) == -1) {
		return false;
	}
	return opt != 0;
}

// Test helper: Get port from socket FD
static int get_socket_port(int fd) {
	struct sockaddr_storage addr;
	socklen_t len = sizeof(addr);
	if (getsockname(fd, reinterpret_cast<struct sockaddr*>(&addr), &len) == -1) {
		return -1;
	}
	
	if (addr.ss_family == AF_INET) {
		return ntohs(reinterpret_cast<struct sockaddr_in*>(&addr)->sin_port);
	} else if (addr.ss_family == AF_INET6) {
		return ntohs(reinterpret_cast<struct sockaddr_in6*>(&addr)->sin6_port);
	}
	return -1;
}

static void test_single_ipv4_address() {
	std::cout << "test_single_ipv4_address... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("127.0.0.1:9001");
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, &events, timeout_config);
	
	server::Server server(cfg, events, pool);
	
	// Verify one listen socket created
	if (server.listen_fds().size() != 1) {
		std::cout << "FAIL (expected 1 listen socket, got " 
		          << server.listen_fds().size() << ")" << std::endl;
		return;
	}
	
	int fd = server.listen_fds()[0];
	
	// Verify socket is listening
	if (!is_listening(fd)) {
		std::cout << "FAIL (socket not listening)" << std::endl;
		return;
	}
	
	// Verify non-blocking
	if (!is_nonblocking(fd)) {
		std::cout << "FAIL (socket not non-blocking)" << std::endl;
		return;
	}
	
	// Verify FD_CLOEXEC
	if (!has_cloexec(fd)) {
		std::cout << "FAIL (socket missing FD_CLOEXEC)" << std::endl;
		return;
	}
	
	// Verify port
	int port = get_socket_port(fd);
	if (port != 9001) {
		std::cout << "FAIL (expected port 9001, got " << port << ")" << std::endl;
		return;
	}
	
	std::cout << "PASS" << std::endl;
}

static void test_multiple_addresses() {
	std::cout << "test_multiple_addresses... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("127.0.0.1:9002");
	srv.listen.push_back("127.0.0.1:9003");
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, &events, timeout_config);
	
	server::Server server(cfg, events, pool);
	
	// Verify two listen sockets created
	if (server.listen_fds().size() != 2) {
		std::cout << "FAIL (expected 2 listen sockets, got " 
		          << server.listen_fds().size() << ")" << std::endl;
		return;
	}
	
	// Both should be listening
	for (size_t i = 0; i < server.listen_fds().size(); ++i) {
		if (!is_listening(server.listen_fds()[i])) {
			std::cout << "FAIL (socket " << i << " not listening)" << std::endl;
			return;
		}
	}
	
	std::cout << "PASS" << std::endl;
}

static void test_ipv6_address() {
	std::cout << "test_ipv6_address... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("[::1]:9004");
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, &events, timeout_config);
	
	try {
		server::Server server(cfg, events, pool);
		
		// Verify socket created
		if (server.listen_fds().size() != 1) {
			std::cout << "FAIL (expected 1 listen socket)" << std::endl;
			return;
		}
		
		int fd = server.listen_fds()[0];
		
		// Verify IPv6
		struct sockaddr_storage addr;
		socklen_t len = sizeof(addr);
		if (getsockname(fd, reinterpret_cast<struct sockaddr*>(&addr), &len) == -1) {
			std::cout << "FAIL (getsockname failed)" << std::endl;
			return;
		}
		
		if (addr.ss_family != AF_INET6) {
			std::cout << "FAIL (not IPv6)" << std::endl;
			return;
		}
		
		std::cout << "PASS" << std::endl;
	} catch (std::exception& e) {
		// IPv6 might not be available on system
		std::cout << "SKIP (IPv6 not available: " << e.what() << ")" << std::endl;
	}
}

static void test_wildcard_address() {
	std::cout << "test_wildcard_address... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("0.0.0.0:9005");
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, &events, timeout_config);
	
	server::Server server(cfg, events, pool);
	
	if (server.listen_fds().size() != 1) {
		std::cout << "FAIL (expected 1 listen socket)" << std::endl;
		return;
	}
	
	int fd = server.listen_fds()[0];
	
	// Verify bound to wildcard
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	if (getsockname(fd, reinterpret_cast<struct sockaddr*>(&addr), &len) == -1) {
		std::cout << "FAIL (getsockname failed)" << std::endl;
		return;
	}
	
	if (addr.sin_addr.s_addr != INADDR_ANY) {
		std::cout << "FAIL (not bound to 0.0.0.0)" << std::endl;
		return;
	}
	
	std::cout << "PASS" << std::endl;
}

static void test_invalid_address_format() {
	std::cout << "test_invalid_address_format... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("invalid");  // Missing port
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, &events, timeout_config);
	
	try {
		server::Server server(cfg, events, pool);
		std::cout << "FAIL (should throw on invalid address)" << std::endl;
	} catch (std::runtime_error& e) {
		std::string msg = e.what();
		if (msg.find("port") != std::string::npos || 
		    msg.find("address") != std::string::npos) {
			std::cout << "PASS" << std::endl;
		} else {
			std::cout << "FAIL (wrong error: " << msg << ")" << std::endl;
		}
	}
}

static void test_invalid_ipv6_format() {
	std::cout << "test_invalid_ipv6_format... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("[::1:8080");  // Missing closing bracket
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, &events, timeout_config);
	
	try {
		server::Server server(cfg, events, pool);
		std::cout << "FAIL (should throw on invalid IPv6)" << std::endl;
	} catch (std::runtime_error& e) {
		std::string msg = e.what();
		if (msg.find("IPv6") != std::string::npos || 
		    msg.find("address") != std::string::npos) {
			std::cout << "PASS" << std::endl;
		} else {
			std::cout << "FAIL (wrong error: " << msg << ")" << std::endl;
		}
	}
}

static void test_port_already_in_use() {
	std::cout << "test_port_already_in_use... " << std::flush;
	
	// Create first server on port 9006
	config::GlobalConfig cfg1;
	config::ServerConfig srv1;
	srv1.listen.push_back("127.0.0.1:9006");
	cfg1.servers.push_back(srv1);
	cfg1.max_connections = 1024;
	
	server::EventSource events1;
	server::TimeSource time_source1;
server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool1(cfg1.max_connections, &time_source1, &events1, timeout_config);
	
	server::Server server1(cfg1, events1, pool1);
	
	// Try to create second server on same port
	config::GlobalConfig cfg2;
	config::ServerConfig srv2;
	srv2.listen.push_back("127.0.0.1:9006");
	cfg2.servers.push_back(srv2);
	cfg2.max_connections = 1024;
	
	server::EventSource events2;
	server::TimeSource time_source2;
	server::ConnectionPool pool2(cfg2.max_connections, &time_source2, &events2, timeout_config);
	
	try {
		server::Server server2(cfg2, events2, pool2);
		std::cout << "FAIL (should fail on port in use)" << std::endl;
	} catch (std::runtime_error& e) {
		std::string msg = e.what();
		if (msg.find("bind") != std::string::npos || 
		    msg.find("failed") != std::string::npos) {
			std::cout << "PASS" << std::endl;
		} else {
			std::cout << "FAIL (wrong error: " << msg << ")" << std::endl;
		}
	}
}

static void test_so_reuseaddr() {
	std::cout << "test_so_reuseaddr... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	srv.listen.push_back("127.0.0.1:9007");
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, &events, timeout_config);
	
	server::Server server(cfg, events, pool);
	
	int fd = server.listen_fds()[0];
	
	// Verify SO_REUSEADDR is set
	int opt = 0;
	socklen_t optlen = sizeof(opt);
	if (getsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, &optlen) == -1) {
		std::cout << "FAIL (getsockopt failed)" << std::endl;
		return;
	}
	
	if (opt == 0) {
		std::cout << "FAIL (SO_REUSEADDR not set)" << std::endl;
		return;
	}
	
	std::cout << "PASS" << std::endl;
}

static void test_no_listen_addresses() {
	std::cout << "test_no_listen_addresses... " << std::flush;
	
	config::GlobalConfig cfg;
	config::ServerConfig srv;
	// No listen addresses
	cfg.servers.push_back(srv);
	cfg.max_connections = 1024;
	
	server::EventSource events;
	server::TimeSource time_source;
server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(cfg.max_connections, &time_source, &events, timeout_config);
	
	try {
		server::Server server(cfg, events, pool);
		std::cout << "FAIL (should fail with no listen addresses)" << std::endl;
	} catch (std::runtime_error& e) {
		std::string msg = e.what();
		if (msg.find("listen") != std::string::npos || 
		    msg.find("address") != std::string::npos) {
			std::cout << "PASS" << std::endl;
		} else {
			std::cout << "FAIL (wrong error: " << msg << ")" << std::endl;
		}
	}
}

int main() {
	std::cout << "Running Server initialization tests...\n" << std::endl;
	
	test_single_ipv4_address();
	test_multiple_addresses();
	test_ipv6_address();
	test_wildcard_address();
	test_invalid_address_format();
	test_invalid_ipv6_format();
	test_port_already_in_use();
	test_so_reuseaddr();
	test_no_listen_addresses();
	
	std::cout << "\nAll Server tests completed!" << std::endl;
	return 0;
}
