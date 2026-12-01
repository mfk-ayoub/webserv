#include "server/EventSource.hpp"
#include "server/TimeSource.hpp"
#include <iostream>
#include <cassert>
#include <unistd.h>
#include <fcntl.h>
#include <sys/epoll.h>
#include <cerrno>
#include <cstring>

// Forward declarations
void test_eventsource_creation();
void test_eventsource_add_modify_delete();
void test_eventsource_pipe_communication();
void test_eventsource_timeout_handling();
void test_eventsource_shutdown();

// Mock handler for testing
class MockHandler : public server::EventHandler {
public:
	MockHandler()
		: event_count_(0)
		, last_events_(0)
		, last_event_fd_(-1)
		, timeout_(false)
		, start_time_(0)
		, timeout_handled_(false) {}

	virtual void handle_event(int event_fd, uint32_t events) {
		++event_count_;
		last_events_ = events;
		last_event_fd_ = event_fd;
	}

	virtual void handle_timeout(time_t /* now */) {
		// Handler closes FD and cleans up
		timeout_handled_ = true;
	}

	virtual bool is_timed_out(time_t now) const {
		if (timeout_) {
			return (now - start_time_) > 2;  // 2s timeout
		}
		return false;
	}

	void enable_timeout(time_t start) {
		timeout_ = true;
		start_time_ = start;
	}

	int event_count() const { return event_count_; }
	uint32_t last_events() const { return last_events_; }
	int last_event_fd() const { return last_event_fd_; }
	bool timeout_handled() const { return timeout_handled_; }

private:
	int event_count_;
	uint32_t last_events_;
	int last_event_fd_;
	bool timeout_;
	time_t start_time_;
	bool timeout_handled_;
};

void test_eventsource_creation() {
	std::cout << "test_eventsource_creation... ";

	server::EventSource source;
	
	// TimeSource should be accessible
	const server::TimeSource& ts = source.time_source();
	assert(ts.now() >= 0);

	std::cout << "OK" << std::endl;
}

void test_eventsource_add_modify_delete() {
	std::cout << "test_eventsource_add_modify_delete... ";

	server::EventSource source;
	MockHandler handler;

	// Create pipe for testing
	int pipefd[2];
	assert(pipe(pipefd) == 0);

	// Set non-blocking
	int flags = fcntl(pipefd[0], F_GETFL, 0);
	assert(fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK) == 0);

	// Add FD
	bool added = source.add_fd(pipefd[0], EPOLLIN | EPOLLET, &handler);
	assert(added);

	// Modify events
	bool modified = source.mod_fd(pipefd[0], EPOLLIN | EPOLLOUT | EPOLLET);
	assert(modified);

	// Delete FD
	bool deleted = source.del_fd(pipefd[0]);
	assert(deleted);

	close(pipefd[0]);
	close(pipefd[1]);

	std::cout << "OK" << std::endl;
}

void test_eventsource_pipe_communication() {
	std::cout << "test_eventsource_pipe_communication... ";

	server::EventSource source;
	MockHandler handler;

	int pipefd[2];
	assert(pipe(pipefd) == 0);

	// Set read end non-blocking
	int flags = fcntl(pipefd[0], F_GETFL, 0);
	assert(fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK) == 0);

	// Add read end to epoll
	assert(source.add_fd(pipefd[0], EPOLLIN | EPOLLET, &handler));

	// Write data to trigger event (in separate process or this needs manual epoll_wait)
	const char* msg = "test";
	ssize_t written = write(pipefd[1], msg, std::strlen(msg));
	assert(written > 0);

	// Note: Can't easily test event dispatch without running event loop
	// This test validates setup - actual dispatch tested in integration

	source.del_fd(pipefd[0]);
	close(pipefd[0]);
	close(pipefd[1]);

	std::cout << "OK" << std::endl;
}

void test_eventsource_timeout_handling() {
	std::cout << "test_eventsource_timeout_handling... ";

	// Create handler with timeout enabled
	MockHandler handler;
	server::TimeSource ts;
	ts.update();
	handler.enable_timeout(ts.now());

	// Initially not timed out
	assert(!handler.is_timed_out(ts.now()));

	// After 3s should timeout (handler uses 2s threshold)
	assert(handler.is_timed_out(ts.now() + 3));

	std::cout << "OK" << std::endl;
}

void test_eventsource_shutdown() {
	std::cout << "test_eventsource_shutdown... ";

	server::EventSource source;

	// Request shutdown
	source.shutdown();

	// run() should exit immediately (can't easily test without thread)
	// This validates API availability

	std::cout << "OK" << std::endl;
}

int main() {
	std::cout << "Running EventSource tests...\n" << std::endl;

	test_eventsource_creation();
	test_eventsource_add_modify_delete();
	test_eventsource_pipe_communication();
	test_eventsource_timeout_handling();
	test_eventsource_shutdown();

	std::cout << "\nAll EventSource tests passed!" << std::endl;
	return 0;
}
