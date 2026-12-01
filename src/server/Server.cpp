#include "server/Server.hpp"
#include "server/Trace.hpp"
#include <sys/socket.h>
#include <netdb.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <stdexcept>
#include <cerrno>
#include <iostream>

namespace server {

Server::Server(const config::GlobalConfig& config,
               EventSource& event_source,
               ConnectionPool& pool)
	: event_source_(event_source)
	, pool_(pool) {
	
	// Create a router for each server block
	for (size_t i = 0; i < config.servers.size(); ++i) {
		try {
			routers_.push_back(new handler::Router(config.servers[i]));
		} catch (...) {
			// Clean up previously allocated routers
			for (size_t k = 0; k < routers_.size(); ++k) {
				delete routers_[k];
			}
			throw;
		}
	}
	
	// Create listen sockets for each server block and map FDs to routers
	for (size_t i = 0; i < config.servers.size(); ++i) {
		const config::ServerConfig& server = config.servers[i];
		handler::Router* router = routers_[i];
		
		// Each server can listen on multiple addresses
		for (size_t j = 0; j < server.listen.size(); ++j) {
			const std::string& address = server.listen[j];
			
			try {
				int fd = create_listen_socket(address);
				listen_fds_.push_back(fd);
				fd_to_router_[fd] = router;  // Map this listen FD to its router
				
				// Register with epoll for EPOLLIN (new connections)
				event_source_.add_fd(fd, EPOLLIN | EPOLLET, this);
			} catch (std::runtime_error& e) {
				// Clean up on failure
				for (size_t k = 0; k < listen_fds_.size(); ++k) {
					close(listen_fds_[k]);
				}
				for (size_t k = 0; k < routers_.size(); ++k) {
					delete routers_[k];
				}
				throw;
			}
		}
	}
	
	if (listen_fds_.empty()) {
		throw std::runtime_error("no listen addresses configured");
	}
}

Server::~Server() {
	// Close all listen sockets
	for (size_t i = 0; i < listen_fds_.size(); ++i) {
		event_source_.del_fd(listen_fds_[i]);
		close(listen_fds_[i]);
	}
	// Delete all routers
	for (size_t i = 0; i < routers_.size(); ++i) {
		delete routers_[i];
	}
}

int Server::create_listen_socket(const std::string& address) {
	std::string host, port;
	parse_address(address, host, port);
	
	// Use getaddrinfo for hostname resolution (IPv4/IPv6)
	struct addrinfo hints;
	std::memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_UNSPEC;      // IPv4 or IPv6
	hints.ai_socktype = SOCK_STREAM;  // TCP
	hints.ai_flags = AI_PASSIVE;      // Bind address (for servers)
	
	struct addrinfo* result = NULL;
	int status = getaddrinfo(host.c_str(), port.c_str(), &hints, &result);
	if (status != 0) {
		throw std::runtime_error(std::string("getaddrinfo failed for ") + address +
		                         ": " + gai_strerror(status));
	}
	
	// Try each address until one succeeds
	int fd = -1;
	struct addrinfo* rp = NULL;
	for (rp = result; rp != NULL; rp = rp->ai_next) {
		// Create socket
		fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
		if (fd == -1) {
			continue;  // Try next address
		}
		
		// Set SO_REUSEADDR to avoid "Address already in use"
		int opt = 1;
		if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
			close(fd);
			fd = -1;
			continue;
		}
		
		// For IPv6 sockets, set IPV6_V6ONLY to prevent dual-stack conflict
		// when binding to both IPv4 and IPv6 on the same port
		if (rp->ai_family == AF_INET6) {
			int v6only = 1;
			if (setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &v6only, sizeof(v6only)) == -1) {
				close(fd);
				fd = -1;
				continue;
			}
		}
		
		// Bind to address
		if (bind(fd, rp->ai_addr, rp->ai_addrlen) == -1) {
			close(fd);
			fd = -1;
			continue;
		}
		
		// Success - break out of loop
		break;
	}
	
	freeaddrinfo(result);
	
	if (fd == -1) {
		throw std::runtime_error(std::string("failed to bind to ") + address);
	}
	
	// Set non-blocking + FD_CLOEXEC
	set_nonblocking(fd);
	
	// Start listening with backlog of 128
	if (listen(fd, 128) == -1) {
		int saved_errno = errno;
		close(fd);
		throw std::runtime_error(std::string("listen failed: ") + 
		                         std::strerror(saved_errno));
	}
	
	return fd;
}

void Server::parse_address(const std::string& address,
                           std::string& host,
                           std::string& port) {
	// Handle IPv6 format: [::1]:8080
	if (!address.empty() && address[0] == '[') {
		size_t bracket_end = address.find(']');
		if (bracket_end == std::string::npos) {
			throw std::runtime_error(std::string("invalid IPv6 address: ") + address);
		}
		
		// Extract host between [ and ]
		host = address.substr(1, bracket_end - 1);
		
		// Port after ]
		if (bracket_end + 1 < address.size() && address[bracket_end + 1] == ':') {
			port = address.substr(bracket_end + 2);
		} else {
			throw std::runtime_error(std::string("missing port in address: ") + address);
		}
	} else {
		// IPv4 or hostname format: 0.0.0.0:8080
		size_t colon = address.rfind(':');  // rfind for IPv6 without brackets
		if (colon == std::string::npos) {
			throw std::runtime_error(std::string("missing port in address: ") + address);
		}
		
		host = address.substr(0, colon);
		port = address.substr(colon + 1);
	}
	
	if (host.empty() || port.empty()) {
		throw std::runtime_error(std::string("invalid address format: ") + address);
	}
}

void Server::set_nonblocking(int fd) {
	// Get current flags
	int flags = fcntl(fd, F_GETFL);
	if (flags == -1) {
		throw std::runtime_error("fcntl F_GETFL failed");
	}
	
	// Set O_NONBLOCK
	if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1) {
		throw std::runtime_error("fcntl F_SETFL failed");
	}
	
	// Set FD_CLOEXEC
	flags = fcntl(fd, F_GETFD);
	if (flags == -1) {
		throw std::runtime_error("fcntl F_GETFD failed");
	}
	
	if (fcntl(fd, F_SETFD, flags | FD_CLOEXEC) == -1) {
		throw std::runtime_error("fcntl F_SETFD failed");
	}
}

// EventHandler interface implementation
void Server::handle_event(int event_fd, uint32_t events) {
	(void)event_fd;  // Server only registers listen sockets, fd is implicit
	TRACE_INT("Server", "handle_event events=", static_cast<int>(events));
	// Handle EPOLLIN on listen socket - new client connections
	if (events & EPOLLIN) {
		TRACE("Server", "Calling accept_connections()");
		accept_connections();
	}
	
	// Handle errors
	if (events & (EPOLLERR | EPOLLHUP)) {
		// Listen socket errors are fatal - will be handled by main loop
		TRACE("Server", "Listen socket error/hangup");
	}
}

void Server::handle_timeout(time_t now) {
	// Listen sockets don't timeout
	(void)now;
}

bool Server::is_timed_out(time_t now) const {
	// Listen sockets never timeout
	(void)now;
	return false;
}

void Server::accept_connections() {
	TRACE("Server", "accept_connections() started");
	// Edge-triggered: MUST loop accept() until EAGAIN on each socket
	// Never stop early - stopping before EAGAIN means we won't get another event
	// for pending connections in the listen backlog.
	// Pool exhaustion handles overload naturally (503 responses).
	
	// Try all listen sockets (may have multiple)
	for (size_t i = 0; i < listen_fds_.size(); ++i) {
		int listen_fd = listen_fds_[i];
		TRACE_INT("Server", "Trying accept on FD ", listen_fd);
		
		// Get the router for this listen socket's server block
		handler::Router* router = fd_to_router_[listen_fd];
		
		while (true) {
			// Accept new connection with peer address (needed for CGI REMOTE_ADDR)
			struct sockaddr_storage peer_addr;
			socklen_t peer_len = sizeof(peer_addr);
			int client_fd = accept(listen_fd, reinterpret_cast<struct sockaddr*>(&peer_addr), &peer_len);
			
			TRACE_INT2("Server", "accept() returned fd=", client_fd, errno);
			
			if (client_fd == -1) {
				if (errno == EAGAIN || errno == EWOULDBLOCK) {
					// No more connections on this listen socket - edge fully drained
					TRACE("Server", "EAGAIN - no more connections");
					break;
				}
				// Other errors: continue to next listen socket
				TRACE("Server", "Accept error");
				break;
			}
			
			TRACE_INT("Server", "Accepted client FD ", client_fd);
			
			// Allocate connection from pool with correct router for this port
			Connection* conn = pool_.acquire(client_fd, peer_addr, router);
			if (!conn) {
				// Pool exhausted - send 503 and close
				send_503_and_close(client_fd);
				continue;
			}
			
			// Set client socket non-blocking + FD_CLOEXEC
			try {
				set_nonblocking(client_fd);
			} catch (std::runtime_error&) {
				// fcntl failed - clean up and continue
				pool_.release(conn);
				continue;
			}
			
			// Register with epoll for EPOLLIN (request reading)
			// Connection handles its own events
			try {
				event_source_.add_fd(client_fd, EPOLLIN | EPOLLET, conn);
			} catch (std::runtime_error&) {
				// epoll registration failed - clean up
				pool_.release(conn);
				continue;
			}
			
			// Connection successfully established
			// Touch updates last_activity_ timestamp via Connection::init()
		}
	}
}

void Server::send_503_and_close(int fd) {
	// HTTP/1.0 503 Service Unavailable response
	const char response[] = 
		"HTTP/1.0 503 Service Unavailable\r\n"
		"Content-Type: text/plain\r\n"
		"Content-Length: 28\r\n"
		"Connection: close\r\n"
		"\r\n"
		"Service temporarily full.\r\n";
	
	// Send directly without epoll (blocking OK - tiny response)
	// Ignore errors - socket will be closed anyway
	send(fd, response, sizeof(response) - 1, 0);
	close(fd);
}

} // namespace server
