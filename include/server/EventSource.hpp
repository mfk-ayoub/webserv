#ifndef SERVER_EVENT_SOURCE_HPP
#define SERVER_EVENT_SOURCE_HPP

#include "server/TimeSource.hpp"
#include <sys/epoll.h>
#include <map>
#include <cstddef>

namespace server {

// Forward declaration
class EventHandler;

/**
 * Epoll-based event dispatcher with edge-triggered I/O.
 * Per Plan step 9: single epoll instance for ALL waitable I/O,
 * edge-triggered mode (EPOLLET), 1s timeout, TimeSource integration.
 */
class EventSource {
public:
	static const int MAX_EVENTS = 128;

	EventSource();
	~EventSource();

	/**
	 * Main event loop - runs until shutdown requested.
	 * Per-iteration: epoll_wait(1s) → clock_.update() → check_timeouts() → dispatch events
	 */
	void run();

	/**
	 * Poll once for testing (non-blocking).
	 * @param timeout_ms Timeout in milliseconds
	 * @return Number of events processed
	 */
	int poll_once(int timeout_ms);

	/**
	 * Request graceful shutdown (sets flag, loop exits after current iteration).
	 */
	void shutdown();

	/**
	 * Register FD for events with associated handler.
	 * @param fd File descriptor
	 * @param events Epoll event mask (EPOLLIN | EPOLLOUT | EPOLLET)
	 * @param handler Callback for events (stored, not owned)
	 * @return true on success, false on error
	 */
	bool add_fd(int fd, uint32_t events, EventHandler* handler);

	/**
	 * Modify events for registered FD.
	 * @param fd File descriptor
	 * @param events New epoll event mask
	 * @return true on success, false on error
	 */
	bool mod_fd(int fd, uint32_t events);

	/**
	 * Unregister FD from epoll.
	 * @param fd File descriptor
	 * @return true on success, false on error
	 */
	bool del_fd(int fd);

	/**
	 * Access TimeSource for timeout checks.
	 */
	const TimeSource& time_source() const { return clock_; }

private:
	int epoll_fd_;
	bool shutdown_requested_;
	TimeSource clock_;
	std::map<int, EventHandler*> handlers_;  // FD -> handler mapping
	struct epoll_event events_[MAX_EVENTS];

	// Non-copyable
	EventSource(const EventSource&);
	EventSource& operator=(const EventSource&);
};

/**
 * Interface for event callbacks.
 * 
 * OWNERSHIP CONTRACT:
 * - Handler owns its FD lifecycle (open/close)
 * - EventSource manages epoll registration only
 * - handle_timeout() must close FD and release resources
 * - EventSource calls del_fd() after handle_timeout() returns true
 */
class EventHandler {
public:
	virtual ~EventHandler() {}

	/**
	 * Handle epoll event for FD.
	 * @param fd The file descriptor that triggered the event
	 * @param events Epoll event flags (EPOLLIN, EPOLLOUT, EPOLLERR, EPOLLHUP)
	 */
	virtual void handle_event(int fd, uint32_t events) = 0;

	/**
	 * Handle timeout event (called when is_timed_out() returns true).
	 * Handler must close FD, release to pool, and clean up resources.
	 * EventSource will call del_fd() after this returns.
	 * @param now Current time from TimeSource
	 */
	virtual void handle_timeout(time_t now) = 0;

	/**
	 * Check if handler timed out.
	 * Called once per event loop iteration after clock update.
	 * @param now Current time from TimeSource
	 * @return true if timed out (handle_timeout will be called)
	 */
	virtual bool is_timed_out(time_t now) const = 0;

	/**
	 * Emergency cleanup when an exception escapes handle_event().
	 * Called by EventSource to release resources (e.g., pool slots).
	 * Default implementation does nothing (for listen sockets).
	 */
	virtual void emergency_cleanup() {}
};

} // namespace server

#endif // SERVER_EVENT_SOURCE_HPP
