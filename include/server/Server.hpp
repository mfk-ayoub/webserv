#ifndef SERVER_SERVER_HPP
#define SERVER_SERVER_HPP

#include "config/Config.hpp"
#include "server/EventSource.hpp"
#include "server/ConnectionPool.hpp"
#include "handler/Router.hpp"
#include <vector>
#include <map>

namespace server {

/**
 * HTTP server managing listen sockets and connections.
 * Per Plan step 10: Parse interface:port from config, use getaddrinfo() for
 * hostname resolution (IPv4/IPv6), create/bind/listen sockets, set O_NONBLOCK,
 * register with EventSource.
 */
class Server : public EventHandler {
public:
	/**
	 * Initialize server with configuration.
	 * Creates listen sockets for all server.listen addresses.
	 * @param config Global configuration
	 * @param event_source Event loop for registration
	 * @param pool Connection pool for client connections
	 * @throws std::runtime_error on socket initialization failure
	 */
	Server(const config::GlobalConfig& config,
	       EventSource& event_source,
	       ConnectionPool& pool);

	~Server();

	/**
	 * Get listen FDs (for testing/inspection).
	 */
	const std::vector<int>& listen_fds() const { return listen_fds_; }

	// EventHandler interface
	void handle_event(int event_fd, uint32_t events);
	void handle_timeout(time_t now);
	bool is_timed_out(time_t now) const;

private:
	EventSource& event_source_;
	ConnectionPool& pool_;
	std::vector<int> listen_fds_;  // Listen socket FDs
	std::vector<handler::Router*> routers_;  // Router per server block
	std::map<int, handler::Router*> fd_to_router_;  // Map listen FD to its router

	/**
	 * Create and bind listen socket for address.
	 * @param address interface:port string (e.g., "0.0.0.0:8080")
	 * @return Listen socket FD
	 * @throws std::runtime_error on failure
	 */
	int create_listen_socket(const std::string& address);

	/**
	 * Parse "host:port" string into components.
	 * Handles IPv6 "[::1]:8080" format.
	 * @param address Address string
	 * @param host Output host/interface
	 * @param port Output port
	 * @throws std::runtime_error on parse failure
	 */
	void parse_address(const std::string& address,
	                   std::string& host,
	                   std::string& port);

	/**
	 * Set socket to non-blocking mode with FD_CLOEXEC.
	 * @param fd Socket file descriptor
	 * @throws std::runtime_error on fcntl failure
	 */
	void set_nonblocking(int fd);

	/**
	 * Accept new connections on listen sockets.
	 * Edge-triggered loop: accept() until EAGAIN.
	 * Rate-limited to 10 accepts per event
	 */
	void accept_connections();

	/**
	 * Send 503 Service Unavailable when pool exhausted.
	 * Uses stack buffer, sends directly without epoll registration.
	 * @param fd Client socket FD
	 */
	void send_503_and_close(int fd);

	// Non-copyable
	Server(const Server&);
	Server& operator=(const Server&);
};

} // namespace server

#endif // SERVER_SERVER_HPP
