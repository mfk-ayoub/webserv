#ifndef SERVER_CONNECTION_POOL_HPP
#define SERVER_CONNECTION_POOL_HPP

#include "server/Connection.hpp"
#include <sys/socket.h>
#include <cstddef>

namespace handler {
	class Router;
}

namespace server {

/**
 * Simple bitset-based connection pool for pre-allocated Connection array.
 * Per Plan step 8: "pre-allocated C-style array Connection pool_[1024], 
 * bitset bool in_use_[1024]"
 * 
 * Note: pool_ allocated on heap due to large size (~80MB with fixed buffers)
 * Capacity configured via constructor from GlobalConfig::max_connections
 */
class ConnectionPool {
public:
	explicit ConnectionPool(size_t capacity, const TimeSource* time_source,
	                        EventSource* event_source,
	                        const Connection::TimeoutConfig& timeout_config);
	~ConnectionPool();
	
	/**
	 * Acquire first available connection from pool.
	 * @param fd File descriptor for new client socket
	 * @param peer_addr Client's network address (for CGI REMOTE_ADDR)
	 * @param router Router for this connection's server block
	 * @return Initialized Connection* or NULL if pool exhausted
	 */
	Connection* acquire(int fd, const struct sockaddr_storage& peer_addr, handler::Router* router);

	/**
	 * Release connection back to pool for reuse.
	 * Closes FD and resets state via Connection::reset().
	 * @param conn Connection to release (must be from this pool)
	 */
	void release(Connection* conn);

	/**
	 * Get current number of active connections.
	 */
	size_t active_count() const;

	/**
	 * Get pool capacity
	 */
	size_t capacity() const { return capacity_; }

private:
	Connection* pool_;
	size_t capacity_;
	const TimeSource* time_source_;
	EventSource* event_source_;  // For CGI pipe registration
	Connection::TimeoutConfig timeout_config_;  // Shared across all connections
	bool in_use_[100000];  // Max from config validation

	// Non-copyable
	ConnectionPool(const ConnectionPool&);
	ConnectionPool& operator=(const ConnectionPool&);
};

} // namespace server

#endif // SERVER_CONNECTION_POOL_HPP
