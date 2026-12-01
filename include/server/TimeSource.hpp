#ifndef SERVER_TIMESOURCE_HPP
#define SERVER_TIMESOURCE_HPP

#include <ctime>
#include <string>

namespace server {

/**
 * Wall-clock time source using /proc/uptime (monotonic time since boot).
 * Regular disk files exempt from epoll per subject v23.
 * Provides ~1s granularity sufficient for HTTP timeouts.
 */
class TimeSource {
public:
	TimeSource();
	
	// Update cached time (call once per epoll_wait cycle)
	void update();
	
	// Get cached time (no syscalls)
	time_t now() const;
	
	// Convenience helper
	time_t elapsed(time_t start) const;

private:
	time_t cached_time_;
	time_t parse_uptime(); // Read and parse /proc/uptime
};

} // namespace server

#endif // SERVER_TIMESOURCE_HPP
