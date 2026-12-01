#include "server/ConnectionPool.hpp"
#include "server/Trace.hpp"
#include <cstring>
#include <stdexcept>

namespace server {

ConnectionPool::ConnectionPool(size_t capacity, const TimeSource* time_source,
                               EventSource* event_source,
                               const Connection::TimeoutConfig& timeout_config)
	: pool_(NULL)
	, capacity_(capacity)
	, time_source_(time_source)
	, event_source_(event_source)
	, timeout_config_(timeout_config) {
	// Allocate connection pool with error handling
	try {
		pool_ = new Connection[capacity];
	} catch (std::bad_alloc&) {
		throw std::runtime_error("failed to allocate connection pool");
	}
	// Initialize bitset to all false (available)
	std::memset(in_use_, 0, sizeof(bool) * capacity);
}

ConnectionPool::~ConnectionPool() {
	// Clean up heap-allocated array
	delete[] pool_;
}

Connection* ConnectionPool::acquire(int fd, const struct sockaddr_storage& peer_addr, handler::Router* router) {
	// Linear scan for first available slot
	for (size_t i = 0; i < capacity_; ++i) {
		if (!in_use_[i]) {
			in_use_[i] = true;
			pool_[i].init(fd, time_source_, &timeout_config_, event_source_, peer_addr, router, this);
			TRACE_POOL("ACQUIRE", fd, active_count(), capacity_);
			return &pool_[i];
		}
	}
	// Pool exhausted
	TRACE_POOL("EXHAUSTED", fd, active_count(), capacity_);
	return NULL;
}

void ConnectionPool::release(Connection* conn) {
	if (!conn) {
		TRACE("Pool", "release called with NULL");
		return;
	}

	// Calculate index via pointer arithmetic (ptrdiff_t for pointer subtraction)
	std::ptrdiff_t diff = conn - pool_;
	
	// Safety: verify pointer within pool bounds
	if (diff < 0 || static_cast<size_t>(diff) >= capacity_) {
		TRACE("Pool", "release: invalid pointer, not from this pool");
		return; // Invalid pointer, not from this pool
	}
	
	size_t index = static_cast<size_t>(diff);
	
#if TRACE_ENABLED
	int fd = conn->fd();  // Get FD before reset clears it
#endif

	// Reset connection (closes FD, clears state)
	conn->reset();
	
	// Mark slot available
	in_use_[index] = false;
	
	TRACE_POOL("RELEASE", fd, active_count(), capacity_);
}

size_t ConnectionPool::active_count() const {
	size_t count = 0;
	for (size_t i = 0; i < capacity_; ++i) {
		if (in_use_[i]) {
			++count;
		}
	}
	return count;
}

} // namespace server
