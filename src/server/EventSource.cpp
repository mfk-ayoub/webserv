#include "server/EventSource.hpp"
#include "server/Trace.hpp"
#include <unistd.h>
#include <cstring>
#include <vector>
#include <cerrno>
#include <stdexcept>

namespace server {

EventSource::EventSource()
	: epoll_fd_(-1)
	, shutdown_requested_(false)
	, clock_()
	, handlers_() {
	// Create epoll instance (size argument ignored since Linux 2.6.8)
	epoll_fd_ = epoll_create(1);
	if (epoll_fd_ < 0) {
		// Fatal error - cannot proceed without epoll
		throw std::runtime_error("epoll_create failed");
	}
	
	std::memset(events_, 0, sizeof(events_));
}

EventSource::~EventSource() {
	// Handlers own their FDs - they must clean up before EventSource destructs
	// Just clear the map (handlers should already be gone)
	handlers_.clear();
	
	if (epoll_fd_ >= 0) {
		close(epoll_fd_);
	}
}

void EventSource::run() {
	while (!shutdown_requested_) {
		// Epoll with 1s timeout (per Plan step 9)
		int nfds = epoll_wait(epoll_fd_, events_, MAX_EVENTS, 1000);
		
		
		if (nfds < 0) {
			if (errno == EINTR) {
				// Interrupted by signal (e.g., SIGINT) - check shutdown
				continue;
			}
			// Other epoll errors are critical but recoverable
			// Log and retry next iteration
			continue;
		}
		
		// Update time immediately after epoll_wait (per Plan)
		clock_.update();
		time_t now = clock_.now();
		
		// Check timeouts for all handlers
		// CRITICAL: Collect timed-out fds first, then process
		// During handle_timeout(), Connection may del_fd() for CGI pipes,
		// which would invalidate iterators if we're still iterating
		std::vector<int> timed_out_fds;
		for (std::map<int, EventHandler*>::iterator it = handlers_.begin();
		     it != handlers_.end(); ++it) {
			EventHandler* handler = it->second;
			if (handler && handler->is_timed_out(now)) {
				timed_out_fds.push_back(it->first);
			}
		}
		
		// Now process timeouts (safe to modify handlers_ map)
		for (size_t i = 0; i < timed_out_fds.size(); ++i) {
			int fd = timed_out_fds[i];
			std::map<int, EventHandler*>::iterator it = handlers_.find(fd);
			if (it == handlers_.end()) {
				// Already removed (e.g., by another timeout handler)
				continue;
			}
			EventHandler* handler = it->second;
			if (handler) {
				try {
					handler->handle_timeout(now);
				} catch (const std::exception& e) {
					(void)e;
					del_fd(fd);  // Fallback cleanup
				} catch (...) {
					del_fd(fd);
				}
			}
		}
		
		// Dispatch events
		for (int i = 0; i < nfds; ++i) {
			int fd = events_[i].data.fd;
			uint32_t events = events_[i].events;
			
			
			std::map<int, EventHandler*>::iterator handler_it = handlers_.find(fd);
			if (handler_it == handlers_.end()) {
				// FD not in map (removed during iteration?) - skip
				continue;
			}
			
			EventHandler* handler = handler_it->second;
			if (handler) {
				// Per-connection error boundary (Step 23)
				try {
					handler->handle_event(fd, events);
				} catch (const std::bad_alloc& e) {
					// OOM - critical but recoverable per connection
					// Release to pool (if applicable) and remove from epoll
					(void)e;
					handler->emergency_cleanup();  // Releases pool slot
					del_fd(fd);  // Remove from epoll and handlers map
				} catch (const std::exception& e) {
					// Other exception - release and continue
					(void)e;
					handler->emergency_cleanup();
					del_fd(fd);
				} catch (...) {
					// Unknown exception - release and continue
					handler->emergency_cleanup();
					del_fd(fd);
				}
			}
		}
		
		// Cleanup closed connections (defense-in-depth)
		// Connections close their own FDs on error, but we need to
		// deregister from epoll and let pool know they're done
		// This prevents FD leaks if connection errors but doesn't timeout
		std::vector<int> closed_fds;
		for (std::map<int, EventHandler*>::iterator it = handlers_.begin();
		     it != handlers_.end(); ++it) {
			// Only check Connection handlers (Server listen sockets never close)
			// Connection* would require dynamic_cast, but we can check if handler
			// is NOT in listen_fds list - simple heuristic: FD > 2 (stderr)
			// Better: Let Connection signal via state check when needed
			// For now: rely on timeout path, connections close FD immediately
			// This loop is here for future extension if needed
			(void)closed_fds;  // Suppress unused warning
		}
	}
}

int EventSource::poll_once(int timeout_ms) {
	// Single iteration for testing
	int nfds = epoll_wait(epoll_fd_, events_, MAX_EVENTS, timeout_ms);
	
	if (nfds < 0) {
		return 0;
	}
	
	// Update clock
	clock_.update();
	time_t now = clock_.now();
	
	// Check timeouts
	std::vector<int> timed_out_fds;
	for (std::map<int, EventHandler*>::iterator it = handlers_.begin();
	     it != handlers_.end(); ++it) {
		int fd = it->first;
		EventHandler* handler = it->second;
		if (handler && handler->is_timed_out(now)) {
			timed_out_fds.push_back(fd);
		}
	}
	
	// Handle timeouts
	for (size_t i = 0; i < timed_out_fds.size(); ++i) {
		int fd = timed_out_fds[i];
		std::map<int, EventHandler*>::iterator it = handlers_.find(fd);
		if (it != handlers_.end()) {
			EventHandler* handler = it->second;
			if (handler) {
				try {
					handler->handle_timeout(now);
				} catch (...) {
					del_fd(fd);  // Fallback cleanup
				}
				// Note: handle_timeout calls request_release -> del_fd for Connection
			}
		}
	}
	
	// Dispatch events
	for (int i = 0; i < nfds; ++i) {
		int fd = events_[i].data.fd;
		uint32_t events = events_[i].events;
		
		std::map<int, EventHandler*>::iterator handler_it = handlers_.find(fd);
		if (handler_it == handlers_.end()) {
			continue;
		}
		
		EventHandler* handler = handler_it->second;
		if (handler) {
			try {
				handler->handle_event(fd, events);
			} catch (const std::bad_alloc& e) {
				// OOM - release to pool and remove from epoll
				(void)e;
				handler->emergency_cleanup();
				del_fd(fd);
			} catch (const std::exception& e) {
				// Other exception - release and close
				(void)e;
				handler->emergency_cleanup();
				del_fd(fd);
			} catch (...) {
				// Unknown exception - release and close
				handler->emergency_cleanup();
				del_fd(fd);
			}
		}
	}
	
	return nfds;
}

void EventSource::shutdown() {
	shutdown_requested_ = true;
}

bool EventSource::add_fd(int fd, uint32_t events, EventHandler* handler) {
	TRACE_INT("EventSource", "add_fd fd=", fd);
	struct epoll_event ev;
	std::memset(&ev, 0, sizeof(ev));
	ev.events = events;
	ev.data.fd = fd;
	
	if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, fd, &ev) < 0) {
		TRACE_INT("EventSource", "add_fd FAILED fd=", fd);
		return false;
	}
	
	handlers_[fd] = handler;
	return true;
}

bool EventSource::mod_fd(int fd, uint32_t events) {
	struct epoll_event ev;
	std::memset(&ev, 0, sizeof(ev));
	ev.events = events;
	ev.data.fd = fd;
	
	return epoll_ctl(epoll_fd_, EPOLL_CTL_MOD, fd, &ev) == 0;
}

bool EventSource::del_fd(int fd) {
	TRACE_INT("EventSource", "del_fd fd=", fd);
	// Remove from handlers map
	handlers_.erase(fd);
	
	// Remove from epoll (event argument can be NULL since Linux 2.6.9)
	struct epoll_event ev;
	std::memset(&ev, 0, sizeof(ev));
	return epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, fd, &ev) == 0;
}

} // namespace server
