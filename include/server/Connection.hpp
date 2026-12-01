#ifndef SERVER_CONNECTION_HPP
#define SERVER_CONNECTION_HPP

#include "http/Parser.hpp"
#include "http/Request.hpp"
#include "http/Response.hpp"
#include "server/TimeSource.hpp"
#include "server/EventSource.hpp"
#include <sys/socket.h>
#include <sys/epoll.h>
#include <cstddef>
#include <ctime>
#include <string>

namespace handler {
	class Router;
}

namespace server {

// Forward declaration for pool reference
class ConnectionPool;

// Connection states for FSM (HTTP/1.0 - no keep-alive)
enum ConnectionState {
	CONN_READING_REQUEST,   // Reading HTTP request
	CONN_PROCESSING,        // Handler processing
	CONN_CGI_WRITING,       // Writing request body to CGI stdin
	CONN_CGI_READING,       // Reading CGI stdout
	CONN_WRITING_RESPONSE,  // Writing HTTP response
	CONN_DRAINING,          // Draining before close
	CONN_CLOSED             // Connection closed
};

// Single client connection with fixed buffers (prevents StringView invalidation)
class Connection : public EventHandler {
public:
	// Timeout configuration (shared across pool)
	struct TimeoutConfig {
		time_t request_timeout;  // Reading request (default 30s)
		time_t cgi_timeout;      // CGI execution (default 300s)
		time_t drain_timeout;    // Graceful close drain (default 5s)
		
		TimeoutConfig()
			: request_timeout(30)
			, cgi_timeout(300)
			, drain_timeout(5) {}
	};

	// Default constructor for array allocation
	Connection();
	
	// Initialize for new client (called after acquire from pool)
	void init(int fd, const TimeSource* time_source, 
	         const TimeoutConfig* timeout_config,
	         EventSource* event_source,
	         const struct sockaddr_storage& peer_addr,
	         handler::Router* router,
	         ConnectionPool* pool);
	
	~Connection();
	
	// File descriptor management
	int fd() const { return fd_; }
	
	// State management
	ConnectionState state() const { return state_; }
	void set_state(ConnectionState state) { state_ = state; }
	
	// Timeout tracking (time_t for consistency with TimeSource)
	time_t last_activity() const { return last_activity_; }
	void touch();
	
	// Fixed buffers (never reallocate - prevents StringView invalidation)
	char* input_buffer() { return input_buffer_; }
	const char* input_buffer() const { return input_buffer_; }
	size_t input_filled() const { return input_filled_; }
	
	char* output_buffer() { return output_buffer_; }
	const char* output_buffer() const { return output_buffer_; }
	size_t output_filled() const { return output_filled_; }
	size_t output_sent() const { return output_sent_; }
	
	// Test-only setters (for unit test buffer verification)
	void set_input_filled(size_t filled) { input_filled_ = filled; }
	void set_output_filled(size_t filled) { output_filled_ = filled; }
	void set_output_sent(size_t sent) { output_sent_ = sent; }
	
	// HTTP Parser (reused in pool)
	http::Parser& parser() { return parser_; }
	
	// Current request (valid after parsing)
	const http::Request& request() const { return request_; }
	
	// Peer address (for CGI REMOTE_ADDR)
	const struct sockaddr_storage& peer_addr() const { return peer_addr_; }
	
	// Convert peer address to string (for CGI REMOTE_ADDR)
	std::string peer_ip_string() const;
	
	// File streaming setup (for large static files, called by handlers)
	void setup_file_streaming(int fd, size_t file_size) {
		streaming_fd_ = fd;
		file_size_ = file_size;
		file_sent_ = 0;
		file_buffer_filled_ = 0;
		file_buffer_sent_ = 0;
	}
	
	// CGI process setup (called by CGIHandler after fork)
	void setup_cgi_process(int stdin_fd, int stdout_fd, pid_t pid) {
		cgi_stdin_fd_ = stdin_fd;
		cgi_stdout_fd_ = stdout_fd;
		cgi_pid_ = pid;
		cgi_start_time_ = time_source_ ? time_source_->now() : 0;
		cgi_body_sent_ = 0;
		cgi_output_.clear();
	}
	
	// File streaming query (for testing)
	bool is_streaming() const { return streaming_fd_ >= 0; }
	size_t streaming_file_size() const { return file_size_; }
	
	// CGI process query and reaping
	bool has_cgi_process() const { return cgi_pid_ > 0; }
	pid_t cgi_pid() const { return cgi_pid_; }
	void reap_cgi_process();  // Non-blocking waitpid, handle exit status
	void register_cgi_pipes(int stdin_fd, int stdout_fd);  // Register pipes with epoll
	
	// Reset for connection pool reuse (closes FD, clears buffers)
	void reset();

	// EventHandler interface (Step 12 will implement handle_event)
	void handle_event(int event_fd, uint32_t events);
	void handle_timeout(time_t now);
	bool is_timed_out(time_t now) const;
	void emergency_cleanup();  // Called by EventSource on exception escape

private:
	// Request reading state machine helpers
	void handle_read_request();
	void handle_write_response();
	void handle_drain();
	void handle_cgi_write();     // Write request body to CGI stdin
	void handle_cgi_read();      // Read CGI stdout
	void parse_cgi_output();     // Parse CGI headers and build response
	
	// Routing dispatch - routes request to handler, handles CGI async
	void dispatch_request();
	
	// State transition helper
	void transition_to_writing();
	void generate_error_response(int status_code, const std::string& message);
	
	// Pool release helper - returns connection to pool (MUST be last call in method)
	void request_release();
	
	int fd_;
	ConnectionState state_;
	const TimeSource* time_source_;  // Pointer allows default constructor
	const TimeoutConfig* timeout_config_;  // Pointer to shared config
	EventSource* event_source_;  // For CGI pipe registration
	ConnectionPool* pool_;  // Owning pool for self-release
	time_t last_activity_;
	time_t drain_start_;  // For DRAINING timeout
	struct sockaddr_storage peer_addr_;  // Client address for CGI
	
	// Fixed buffers per Plan (never reallocate)
	char input_buffer_[16384];   // 16KB request buffer
	size_t input_filled_;
	
	char output_buffer_[65536];  // 64KB response buffer
	size_t output_filled_;
	size_t output_sent_;         // For partial writes
	
	http::Parser parser_;
	http::Request request_;
	http::Response response_;
	handler::Router* router_;  // Router for request dispatch
	
	// File streaming state (for large static files >64KB)
	int streaming_fd_;           // File descriptor (-1 if none)
	size_t file_size_;           // Total file size
	size_t file_sent_;           // Total bytes sent from file
	char file_buffer_[65536];    // 64KB chunk buffer for file reads
	size_t file_buffer_filled_;  // Valid bytes in file_buffer_
	size_t file_buffer_sent_;    // Bytes sent from current buffer
	
	// CGI process state (for async CGI I/O)
	int cgi_stdin_fd_;           // Pipe to CGI stdin (-1 if none)
	int cgi_stdout_fd_;          // Pipe from CGI stdout (-1 if none)
	pid_t cgi_pid_;              // Child process ID (0 if none)
	time_t cgi_start_time_;      // CGI start time for timeout
	size_t cgi_body_sent_;       // Bytes of request.body written to stdin
	std::string cgi_output_;     // Accumulated CGI stdout output
	
	// CGI response streaming state (for large CGI output >64KB)
	std::string cgi_response_body_;     // CGI body to stream (parsed from cgi_output_)
	size_t cgi_response_body_sent_;     // Bytes of CGI body sent
	
	// Non-copyable
	Connection(const Connection&);
	Connection& operator=(const Connection&);
};

} // namespace server

#endif // SERVER_CONNECTION_HPP
