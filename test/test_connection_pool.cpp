#include "server/Connection.hpp"
#include "server/ConnectionPool.hpp"
#include "server/TimeSource.hpp"
#include <iostream>
#include <cassert>
#include <cstring>
#include <unistd.h>
#include <cerrno>

// Forward declarations
void test_connection_pool_basic();
void test_connection_pool_exhaustion();
void test_connection_timeout();
void test_connection_state_machine();
void test_connection_buffers();
void test_connection_fd_lifecycle();

void test_connection_pool_basic() {
	std::cout << "test_connection_pool_basic... ";
	
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(1024, &time_source, NULL, timeout_config);
	
	assert(pool.active_count() == 0);
	
	// Create pipe for mock fds
	int pipefd1[2], pipefd2[2];
	assert(pipe(pipefd1) == 0);
	assert(pipe(pipefd2) == 0);
	
	// Acquire first connection
	struct sockaddr_storage peer_addr = {};
	server::Connection* conn1 = pool.acquire(pipefd1[0], peer_addr, NULL);
	assert(conn1 != NULL);
	assert(conn1->fd() == pipefd1[0]);
	assert(conn1->state() == server::CONN_READING_REQUEST);
	assert(pool.active_count() == 1);
	
	// Acquire second connection
	server::Connection* conn2 = pool.acquire(pipefd2[0], peer_addr, NULL);
	assert(conn2 != NULL);
	assert(conn2 != conn1);
	assert(conn2->fd() == pipefd2[0]);
	assert(pool.active_count() == 2);
	
	// Release first connection (closes FD)
	pool.release(conn1);
	assert(pool.active_count() == 1);
	
	// Reacquire should reuse conn1 slot with new FD
	int pipefd3[2];
	assert(pipe(pipefd3) == 0);
	server::Connection* conn3 = pool.acquire(pipefd3[0], peer_addr, NULL);
	assert(conn3 == conn1);  // Same memory location
	assert(conn3->fd() == pipefd3[0]);  // New FD
	assert(conn3->state() == server::CONN_READING_REQUEST);  // Reset state
	assert(pool.active_count() == 2);
	
	// Cleanup
	pool.release(conn2);
	pool.release(conn3);
	close(pipefd1[1]);
	close(pipefd2[1]);
	close(pipefd3[1]);
	
	std::cout << "OK" << std::endl;
}

void test_connection_pool_exhaustion() {
	std::cout << "test_connection_pool_exhaustion... ";
	
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(1024, &time_source, NULL, timeout_config);
	
	// Acquire MAX_CONNECTIONS
	server::Connection* conns[1024];
	struct sockaddr_storage peer_addr = {};
	for (size_t i = 0; i < 1024; ++i) {
		int pipefd[2];
		assert(pipe(pipefd) == 0);
		conns[i] = pool.acquire(pipefd[0], peer_addr, NULL);
		assert(conns[i] != NULL);
		close(pipefd[1]);  // Close write end immediately
	}
	
	assert(pool.active_count() == 1024);
	
	// Pool exhausted
	int pipefd[2];
	assert(pipe(pipefd) == 0);
	server::Connection* overflow = pool.acquire(pipefd[0], peer_addr, NULL);
	assert(overflow == NULL);
	close(pipefd[0]);
	close(pipefd[1]);
	
	// Release one
	pool.release(conns[0]);
	assert(pool.active_count() == pool.capacity() - 1);
	
	// Can acquire again
	assert(pipe(pipefd) == 0);
	server::Connection* reacquired = pool.acquire(pipefd[0], peer_addr, NULL);
	assert(reacquired == conns[0]);
	close(pipefd[1]);
	
	// Cleanup remaining
	pool.release(reacquired);
	for (size_t i = 1; i < 1024; ++i) {
		pool.release(conns[i]);
	}
	
	assert(pool.active_count() == 0);
	
	std::cout << "OK" << std::endl;
}

void test_connection_timeout() {
	std::cout << "test_connection_timeout... ";
	
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(1024, &time_source, NULL, timeout_config);
	
	// Create pipe for mock fd
	int pipefd[2];
	assert(pipe(pipefd) == 0);
	
	struct sockaddr_storage peer_addr = {};
	server::Connection* conn = pool.acquire(pipefd[0], peer_addr, NULL);
	assert(conn != NULL);
	
	// Initially not timed out
	assert(!conn->is_timed_out(5));
	
	// Touch updates activity
	time_t before = conn->last_activity();
	sleep(1);  // 1 second to ensure time difference
	conn->touch();
	assert(conn->last_activity() >= before);
	
	pool.release(conn);
	close(pipefd[1]);
	
	std::cout << "OK" << std::endl;
}

void test_connection_state_machine() {
	std::cout << "test_connection_state_machine... ";
	
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(1024, &time_source, NULL, timeout_config);
	
	int pipefd[2];
	assert(pipe(pipefd) == 0);
	
	struct sockaddr_storage peer_addr = {};
	server::Connection* conn = pool.acquire(pipefd[0], peer_addr, NULL);
	assert(conn != NULL);
	
	// Initial state
	assert(conn->state() == server::CONN_READING_REQUEST);
	
	// State transitions
	conn->set_state(server::CONN_PROCESSING);
	assert(conn->state() == server::CONN_PROCESSING);
	
	conn->set_state(server::CONN_WRITING_RESPONSE);
	assert(conn->state() == server::CONN_WRITING_RESPONSE);
	
	conn->set_state(server::CONN_DRAINING);
	assert(conn->state() == server::CONN_DRAINING);
	
	conn->set_state(server::CONN_CLOSED);
	assert(conn->state() == server::CONN_CLOSED);
	
	pool.release(conn);
	close(pipefd[1]);
	
	std::cout << "OK" << std::endl;
}

void test_connection_buffers() {
	std::cout << "test_connection_buffers... ";
	
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(1024, &time_source, NULL, timeout_config);
	
	int pipefd[2];
	assert(pipe(pipefd) == 0);
	
	struct sockaddr_storage peer_addr = {};
	server::Connection* conn = pool.acquire(pipefd[0], peer_addr, NULL);
	assert(conn != NULL);
	
	// Input buffer - fixed char array
	assert(conn->input_filled() == 0);
	const char* data = "GET / HTTP/1.0\r\n";
	std::memcpy(conn->input_buffer(), data, std::strlen(data));
	conn->set_input_filled(std::strlen(data));
	assert(conn->input_filled() == 16);
	
	// Output buffer
	assert(conn->output_filled() == 0);
	const char* resp = "HTTP/1.0 200 OK\r\n";
	std::memcpy(conn->output_buffer(), resp, std::strlen(resp));
	conn->set_output_filled(std::strlen(resp));
	assert(conn->output_filled() == 17);
	
	// Output sent tracking
	conn->set_output_sent(10);
	assert(conn->output_sent() == 10);
	
	// Release clears buffers
	pool.release(conn);
	
	// Reacquire same slot
	int pipefd2[2];
	assert(pipe(pipefd2) == 0);
	server::Connection* conn2 = pool.acquire(pipefd2[0], peer_addr, NULL);
	assert(conn2 == conn);  // Same slot reused
	assert(conn2->input_filled() == 0);  // Reset cleared
	assert(conn2->output_filled() == 0);
	assert(conn2->output_sent() == 0);
	assert(conn2->state() == server::CONN_READING_REQUEST);
	
	pool.release(conn2);
	close(pipefd[1]);
	close(pipefd2[1]);
	
	std::cout << "OK" << std::endl;
}

void test_connection_fd_lifecycle() {
	std::cout << "test_connection_fd_lifecycle... ";
	
	server::TimeSource time_source;
	server::Connection::TimeoutConfig timeout_config;
	server::ConnectionPool pool(1024, &time_source, NULL, timeout_config);
	
	int pipefd[2];
	assert(pipe(pipefd) == 0);
	int original_fd = pipefd[0];
	
	struct sockaddr_storage peer_addr = {};
	server::Connection* conn = pool.acquire(original_fd, peer_addr, NULL);
	assert(conn != NULL);
	assert(conn->fd() == original_fd);
	
	// Release closes FD
	pool.release(conn);
	
	// Verify FD was closed (read on closed fd returns -1/EBADF)
	char buf[1];
	errno = 0;
	ssize_t result = read(original_fd, buf, 1);
	assert(result == -1);
	assert(errno == EBADF);  // Bad file descriptor
	
	close(pipefd[1]);
	
	std::cout << "OK" << std::endl;
}

int main() {
	std::cout << "Running ConnectionPool tests...\n" << std::endl;
	
	test_connection_pool_basic();
	test_connection_pool_exhaustion();
	test_connection_timeout();
	test_connection_state_machine();
	test_connection_buffers();
	test_connection_fd_lifecycle();
	
	std::cout << "\nAll ConnectionPool tests passed!" << std::endl;
	return 0;
}
