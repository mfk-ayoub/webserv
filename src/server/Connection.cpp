#include "server/Connection.hpp"
#include "server/ConnectionPool.hpp"
#include "server/Trace.hpp"
#include "handler/Router.hpp"
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <sstream>
#include <signal.h>
#include <arpa/inet.h>
#include <iostream>

namespace server {

// Default constructor for array allocation
Connection::Connection()
	: fd_(-1)
	, state_(CONN_CLOSED)
	, time_source_(NULL)
	, timeout_config_(NULL)
	, event_source_(NULL)
	, pool_(NULL)
	, last_activity_(0)
	, drain_start_(0)
	, input_filled_(0)
	, output_filled_(0)
	, output_sent_(0)
	, parser_()
	, request_()
	, response_()
	, router_(NULL)
	, streaming_fd_(-1)
	, file_size_(0)
	, file_sent_(0)
	, file_buffer_filled_(0)
	, file_buffer_sent_(0)
	, cgi_stdin_fd_(-1)
	, cgi_stdout_fd_(-1)
	, cgi_pid_(0)
	, cgi_start_time_(0)
	, cgi_body_sent_(0) {
	std::memset(&peer_addr_, 0, sizeof(peer_addr_));
}

// Initialize for new client (after acquire from pool)
void Connection::init(int fd, const TimeSource* time_source,
                     const TimeoutConfig* timeout_config,
                     EventSource* event_source,
                     const struct sockaddr_storage& peer_addr,
                     handler::Router* router,
                     ConnectionPool* pool) {
	fd_ = fd;
	time_source_ = time_source;
	timeout_config_ = timeout_config;
	event_source_ = event_source;
	pool_ = pool;
	peer_addr_ = peer_addr;
	router_ = router;
	state_ = CONN_READING_REQUEST;
	last_activity_ = time_source->now();
	
	TRACE_CONN(fd, "INIT", "READING_REQUEST");
	
	// Reset file streaming state
	streaming_fd_ = -1;
	file_size_ = 0;
	file_sent_ = 0;
	file_buffer_filled_ = 0;
	file_buffer_sent_ = 0;
	
	// Reset CGI state
	cgi_stdin_fd_ = -1;
	cgi_stdout_fd_ = -1;
	cgi_pid_ = 0;
	cgi_start_time_ = 0;
	cgi_body_sent_ = 0;
	cgi_output_.clear();
	cgi_response_body_.clear();
	cgi_response_body_sent_ = 0;
	
	drain_start_ = 0;
	input_filled_ = 0;
	output_filled_ = 0;
	output_sent_ = 0;
	parser_.reset();
	request_ = http::Request();
	response_ = http::Response();
}

Connection::~Connection() {
	// Destructor called only on server shutdown
	// Individual connections cleaned via reset()
	if (fd_ >= 0) {
		close(fd_);
	}
}

void Connection::touch() {
	if (time_source_) {
		last_activity_ = time_source_->now();
	}
}

std::string Connection::peer_ip_string() const {
	char ip_str[INET6_ADDRSTRLEN];
	
	// Check address family
	if (peer_addr_.ss_family == AF_INET) {
		// IPv4
		const struct sockaddr_in* addr4 = reinterpret_cast<const struct sockaddr_in*>(&peer_addr_);
		if (inet_ntop(AF_INET, &addr4->sin_addr, ip_str, sizeof(ip_str)) != NULL) {
			return std::string(ip_str);
		}
	} else if (peer_addr_.ss_family == AF_INET6) {
		// IPv6
		const struct sockaddr_in6* addr6 = reinterpret_cast<const struct sockaddr_in6*>(&peer_addr_);
		if (inet_ntop(AF_INET6, &addr6->sin6_addr, ip_str, sizeof(ip_str)) != NULL) {
			return std::string(ip_str);
		}
	}
	
	// Fallback if conversion fails
	return "0.0.0.0";
}

void Connection::reset() {
#if TRACE_ENABLED
	int old_fd = fd_;  // Save for trace
#endif
	
	// CRITICAL: Close FD before reuse (prevents FD leak in pool)
	if (fd_ >= 0) {
		close(fd_);
		fd_ = -1;
	}
	
	// Close streaming file descriptor if open
	if (streaming_fd_ >= 0) {
		close(streaming_fd_);
		streaming_fd_ = -1;
	}
	
	// Close CGI pipes if open (remove from epoll first)
	if (cgi_stdin_fd_ >= 0) {
		if (event_source_) event_source_->del_fd(cgi_stdin_fd_);
		close(cgi_stdin_fd_);
		cgi_stdin_fd_ = -1;
	}
	if (cgi_stdout_fd_ >= 0) {
		if (event_source_) event_source_->del_fd(cgi_stdout_fd_);
		close(cgi_stdout_fd_);
		cgi_stdout_fd_ = -1;
	}
	// Note: CGI process reaping handled separately in event loop
	
	state_ = CONN_CLOSED;
	
	TRACE_CONN(old_fd, "RESET", "CLOSED");
	
	last_activity_ = 0;
	drain_start_ = 0;
	input_filled_ = 0;
	output_filled_ = 0;
	output_sent_ = 0;
	file_size_ = 0;
	file_sent_ = 0;
	file_buffer_filled_ = 0;
	file_buffer_sent_ = 0;
	parser_.reset();
	request_ = http::Request();
	response_ = http::Response();
	router_ = NULL;
	pool_ = NULL;  // Clear pool reference on reset
}

// Release this connection back to the pool
// CRITICAL: After calling this, 'this' may be reused immediately.
// Do NOT access any member variables after this call!
void Connection::request_release() {
	if (pool_) {
		// Remove from epoll before release (prevents events on freed connection)
		if (event_source_ && fd_ >= 0) {
			event_source_->del_fd(fd_);
		}
		TRACE_CONN(fd_, "RELEASE", "returning to pool");
		pool_->release(this);
		// DO NOT ACCESS ANY MEMBERS AFTER THIS POINT
	}
}

// Emergency cleanup when exception escapes handle_event
// Called by EventSource to ensure pool slot is released
void Connection::emergency_cleanup() {
	TRACE_CONN(fd_, "EMERGENCY", "cleanup on exception");
	request_release();
}


// State transition helper - registers EPOLLOUT when moving to writing state
void Connection::transition_to_writing() {
	TRACE_CONN(fd_, "STATE", "WRITING_RESPONSE");
	state_ = CONN_WRITING_RESPONSE;
	
	// Reset activity time to prevent immediate timeout after CGI completion
	if (time_source_) {
		last_activity_ = time_source_->now();
	}
	
	// Only register EPOLLOUT if EventSource is available (NULL in unit tests)
	if (event_source_ != NULL) {
		event_source_->mod_fd(fd_, EPOLLOUT | EPOLLET);
	}
}

// EventHandler interface implementation
void Connection::handle_event(int event_fd, uint32_t events) {
	
	TRACE_INT2("Conn", "handle_event fd=", event_fd, static_cast<int>(events));
	
	// Handle error conditions first
	// CRITICAL: Error handling depends on which fd triggered and current state
	if (events & (EPOLLERR | EPOLLHUP)) {
		// Check if this is for client socket or CGI pipe
		if (event_fd == fd_) {
			// Event on client socket
			if (state_ == CONN_CGI_WRITING || state_ == CONN_CGI_READING) {
				// In CGI state, client EPOLLHUP just means client closed write
				// This is normal - client sent request, waiting for response
				// We should continue reading CGI output
				// Just ignore client HUP during CGI processing
				return;
			}
			TRACE_CONN(fd_, "ERROR/HUP", "releasing to pool");
			// Connection error or hangup - release back to pool
			request_release();
			return;
		} else if (event_fd == cgi_stdout_fd_) {
			// EPOLLHUP on CGI stdout - CGI process finished
			// Handle the remaining data, then complete
			handle_cgi_read();  // Read any remaining data
			return;
		} else if (event_fd == cgi_stdin_fd_) {
			// EPOLLHUP on CGI stdin - pipe broken
			// This shouldn't happen normally, but handle gracefully
			return;
		}
	}
	
	// State machine dispatch
	if (state_ == CONN_READING_REQUEST && (events & EPOLLIN)) {
		handle_read_request();
		
	} else if (state_ == CONN_CGI_WRITING || state_ == CONN_CGI_READING) {
		// CRITICAL: Both CGI pipes (stdin/stdout) are registered simultaneously
		// Events can arrive on either FD at any time. We must handle both directions
		// concurrently to prevent deadlock:
		// - Child may produce output while parent is still writing input
		// - If we ignore stdout events during WRITING state, pipe buffer fills,
		//   child blocks on write, parent waits for EPOLLOUT on stdin → DEADLOCK
		//
		// Solution: Always check both directions when in CGI states.
		// Order matters: drain output first (prevent buffer fill), then write input.
		
		if (events & EPOLLIN) {
			// Stdout readable - drain it (may be in WRITING or READING state)
			handle_cgi_read();
		}
		
		if (state_ == CONN_CGI_WRITING && (events & EPOLLOUT)) {
			// Stdin writable and still have data to write
			// Note: handle_cgi_write() may transition to CONN_CGI_READING
			handle_cgi_write();
		}
		
	} else if (state_ == CONN_WRITING_RESPONSE && (events & EPOLLOUT)) {
		handle_write_response();
	} else if (state_ == CONN_DRAINING && (events & EPOLLIN)) {
		handle_drain();
	}
}

void Connection::handle_read_request() {
	// Edge-triggered: loop recv() until EAGAIN
	while (true) {
		// Check buffer capacity
		size_t capacity = sizeof(input_buffer_);
		size_t remaining = capacity - input_filled_;
		
		// If buffer full, try parsing first (might trigger rollback)
		if (remaining == 0) {
			// Parse incrementally with reparse strategy
			// CRITICAL: Only reset if not already parsing body
			if (parser_.state() != http::Parser::BODY) {
				parser_.reset();
			}
			parser::InputStream stream(input_buffer_, input_filled_);
			parser::ParseResult<http::Request> result = parser_.parse(stream);
			
			if (result.is_valid()) {
				// Request complete - dispatch to router
				request_ = result.value();
				state_ = CONN_PROCESSING;
				dispatch_request();
				return;
				
			} else if (result.is_invalid()) {
				// Parse error - map to appropriate HTTP status code
				std::string error_msg = result.error_message();
				int status = 400;
				if (error_msg.find("Unsupported HTTP method") != std::string::npos) {
					status = 501;
				} else if (error_msg.find("411 Length Required") != std::string::npos) {
					status = 411;
				} else if (error_msg.find("431") != std::string::npos) {
					status = 431;
				} else if (error_msg.find("501 Not Implemented") != std::string::npos) {
					status = 501;
				}
				generate_error_response(status, error_msg);
				transition_to_writing();
				return;
				
			} else {
				// result.is_partial() - need more data
				// CRITICAL: Protected Header Zone buffer management
				// After headers are parsed, body goes into separate region
				// When body bytes are copied to request_.body, we can discard them
				size_t reset_point = parser_.consumed_bytes();
				if (reset_point > 0 && reset_point < input_filled_) {
					// We're in BODY state, headers are at buffer[0...reset_point]
					// Body chunk has been copied to request_.body
					// Reset cursor to end of protected header zone
					input_filled_ = reset_point;
					// Next recv() will append at buffer[reset_point], overwriting old body
					// Recalculate remaining capacity
					remaining = capacity - input_filled_;
					if (remaining == 0) {
						// Still no space even after rollback - headers too large
						generate_error_response(431, "Request Header Fields Too Large");
						transition_to_writing();
						return;
					}
					// Continue to recv more body data
				} else {
					// Not in BODY state or no rollback happened - buffer truly full
					generate_error_response(431, "Request Header Fields Too Large");
					transition_to_writing();
					return;
				}
			}
		}
		
		// Attempt non-blocking recv
		ssize_t n = recv(fd_, input_buffer_ + input_filled_, remaining, 0);
		
		
		if (n > 0) {
			// Data received
			input_filled_ += static_cast<size_t>(n);
			touch();  // Update last_activity_
			
			
			// Parse incrementally with reparse strategy
			// CRITICAL: Only reset if not already parsing body
			// During body streaming, keep parser state (body_received_, request_.body)
			if (parser_.state() != http::Parser::BODY) {
				parser_.reset();
			}
			parser::InputStream stream(input_buffer_, input_filled_);
			parser::ParseResult<http::Request> result = parser_.parse(stream);
			
			
			if (result.is_valid()) {
				// Request complete - dispatch to router
				request_ = result.value();
				state_ = CONN_PROCESSING;
				dispatch_request();
				return;
				
			} else if (result.is_invalid()) {
				// Parse error - map to appropriate HTTP status code
				std::string error_msg = result.error_message();
				int status = 400;
				if (error_msg.find("Unsupported HTTP method") != std::string::npos) {
					status = 501;
				} else if (error_msg.find("411 Length Required") != std::string::npos) {
					status = 411;
				} else if (error_msg.find("431") != std::string::npos) {
					status = 431;
				} else if (error_msg.find("501 Not Implemented") != std::string::npos) {
					status = 501;
				}
				generate_error_response(status, error_msg);
				transition_to_writing();
				return;
				
			} else {
				// result.is_partial() - need more data
				// CRITICAL: Protected Header Zone buffer management
				// After headers are parsed, body goes into separate region
				// When body bytes are copied to request_.body, we can discard them
				size_t reset_point = parser_.consumed_bytes();
				if (reset_point > 0 && reset_point < input_filled_) {
					// We're in BODY state, headers are at buffer[0...reset_point]
					// Body chunk has been copied to request_.body
					// Reset cursor to end of protected header zone
					input_filled_ = reset_point;
					// Next recv() will append at buffer[reset_point], overwriting old body
				}
				// Continue reading in next iteration or next EPOLLIN event
			}
			
		} else if (n == 0) {
			// Client closed connection (EOF)
			request_release();
			return;
			
		} else {
			// n < 0: error or would block
			if (errno == EAGAIN || errno == EWOULDBLOCK) {
				// Edge-triggered exhaustion - normal, wait for next EPOLLIN
				return;
			}
			// Real error (ECONNRESET, etc.) - close connection
			request_release();
			return;
		}
	}
}

void Connection::handle_write_response() {
	// Step 18: Response transmission with file streaming support
	// Phase 1: Send response headers/body from output_buffer_
	// Phase 2: Stream large files if present (streaming_fd_ != -1)
	
	// Phase 1: Send output buffer
	while (output_sent_ < output_filled_) {
		size_t remaining = output_filled_ - output_sent_;
		ssize_t n = send(fd_, output_buffer_ + output_sent_, remaining, 0);
		
		if (n > 0) {
			output_sent_ += static_cast<size_t>(n);
			touch();  // Update last_activity_
			
			if (output_sent_ >= output_filled_) {
				// Output buffer fully sent
				// Check for CGI body to stream (Phase 3)
				if (!cgi_response_body_.empty()) {
					// Fall through to Phase 3 (CGI body streaming)
					break;
				}
				if (streaming_fd_ == -1) {
					// No file to stream - response complete
					shutdown(fd_, SHUT_WR);  // Send FIN
					state_ = CONN_DRAINING;
					if (time_source_) drain_start_ = time_source_->now();
					// Modify epoll to EPOLLIN only (drain phase)
					if (event_source_) {
						event_source_->mod_fd(fd_, EPOLLIN | EPOLLET);
					}
					return;
				}
				// Fall through to Phase 2 (file streaming)
				break;
			}
			// Partial write - continue loop
			
		} else if (n == 0) {
			// Should not happen with send() on stream socket
			request_release();
			return;
			
		} else {
			// n < 0: error or would block
			if (errno == EAGAIN || errno == EWOULDBLOCK) {
				// Edge-triggered exhaustion - wait for next EPOLLOUT
				return;
			}
			// Real error - close connection
			request_release();
			return;
		}
	}
	
	// Phase 2: Stream file if present
	if (streaming_fd_ != -1) {
		while (file_sent_ < file_size_) {
			// If file_buffer_ is empty or fully sent, read next chunk
			if (file_buffer_sent_ >= file_buffer_filled_) {
				// Read next chunk from file (synchronous - regular file exempt from epoll)
				size_t to_read = file_size_ - file_sent_;
				if (to_read > sizeof(file_buffer_)) {
					to_read = sizeof(file_buffer_);
				}
				
				ssize_t n = read(streaming_fd_, file_buffer_, to_read);
				if (n < 0) {
					// Read error - abort with 500
					close(streaming_fd_);
					streaming_fd_ = -1;
					generate_error_response(500, "File read error");
					output_sent_ = 0;
					transition_to_writing();
					return;
				} else if (n == 0) {
					// Unexpected EOF - file truncated?
					close(streaming_fd_);
					streaming_fd_ = -1;
					request_release();
					return;
				}
				
				file_buffer_filled_ = static_cast<size_t>(n);
				file_buffer_sent_ = 0;
			}
			
			// Send chunk from file_buffer_
			size_t remaining = file_buffer_filled_ - file_buffer_sent_;
			ssize_t n = send(fd_, file_buffer_ + file_buffer_sent_, remaining, 0);
			
			if (n > 0) {
				file_buffer_sent_ += static_cast<size_t>(n);
				file_sent_ += static_cast<size_t>(n);
				touch();  // Update last_activity_
				
				if (file_sent_ >= file_size_) {
					// File fully sent - close and transition to draining
					close(streaming_fd_);
					streaming_fd_ = -1;
					shutdown(fd_, SHUT_WR);  // Send FIN
					state_ = CONN_DRAINING;
					if (time_source_) drain_start_ = time_source_->now();
					// Modify epoll to EPOLLIN only (drain phase)
					if (event_source_) {
						event_source_->mod_fd(fd_, EPOLLIN | EPOLLET);
					}
					return;
				}
				// Continue loop to send more or read next chunk
				
			} else if (n == 0) {
				// Should not happen with send() on stream socket
				close(streaming_fd_);
				streaming_fd_ = -1;
				request_release();
				return;
				
			} else {
				// n < 0: error or would block
				if (errno == EAGAIN || errno == EWOULDBLOCK) {
					// Edge-triggered exhaustion - partial send completed
					// file_buffer_sent_ tracks offset, resume on next EPOLLOUT
					return;
				}
				// Real error - close connection
				close(streaming_fd_);
				streaming_fd_ = -1;
				request_release();
				return;
			}
		}
	}
	
	// Phase 3: Stream CGI response body if present
	if (!cgi_response_body_.empty()) {
		while (cgi_response_body_sent_ < cgi_response_body_.size()) {
			size_t remaining = cgi_response_body_.size() - cgi_response_body_sent_;
			ssize_t n = send(fd_, cgi_response_body_.data() + cgi_response_body_sent_, remaining, 0);
			
			if (n > 0) {
				cgi_response_body_sent_ += static_cast<size_t>(n);
				touch();
				
				if (cgi_response_body_sent_ >= cgi_response_body_.size()) {
					// CGI body fully sent - transition to draining
					cgi_response_body_.clear();  // Free memory
					shutdown(fd_, SHUT_WR);
					state_ = CONN_DRAINING;
					if (time_source_) drain_start_ = time_source_->now();
					if (event_source_) {
						event_source_->mod_fd(fd_, EPOLLIN | EPOLLET);
					}
					return;
				}
				// Continue loop to send more
				
			} else if (n == 0) {
				request_release();
				return;
				
			} else {
				if (errno == EAGAIN || errno == EWOULDBLOCK) {
					// Edge-triggered - resume on next EPOLLOUT
					return;
				}
				request_release();
				return;
			}
		}
	}
}

void Connection::handle_drain() {
	// Graceful close: drain peer's final transmission
	// Per Plan Step 19: call recv() and discard data until peer FIN (returns 0)
	// or drain timeout (5s) expires
	
	char discard_buffer[4096];
	
	while (true) {
		ssize_t n = recv(fd_, discard_buffer, sizeof(discard_buffer), 0);
		
		if (n > 0) {
			// Received data - discard and continue draining
			continue;
		} else if (n == 0) {
			// Peer sent FIN - clean shutdown complete
			request_release();
			return;
		} else {
			// n < 0: error or would block
			if (errno == EAGAIN || errno == EWOULDBLOCK) {
				// Edge-triggered exhaustion - wait for next EPOLLIN
				return;
			}
			// Real error - force close
			request_release();
			return;
		}
	}
}

void Connection::handle_cgi_write() {
	// Write request body to CGI stdin non-blocking
	if (cgi_stdin_fd_ < 0) {
		// stdin already closed or not set
		state_ = CONN_CGI_READING;
		return;
	}
	
	// Write chunks until EAGAIN or complete
	while (cgi_body_sent_ < request_.body.size()) {
		ssize_t n = write(cgi_stdin_fd_,
		                  request_.body.data() + cgi_body_sent_,
		                  request_.body.size() - cgi_body_sent_);
		
		if (n > 0) {
			cgi_body_sent_ += static_cast<size_t>(n);
		} else if (n < 0) {
			if (errno == EAGAIN || errno == EWOULDBLOCK) {
				// Would block - wait for next EPOLLOUT
				return;
			} else if (errno == EPIPE) {
				// CGI closed stdin - abnormal but continue reading output
				if (event_source_) event_source_->del_fd(cgi_stdin_fd_);
				close(cgi_stdin_fd_);
				cgi_stdin_fd_ = -1;
				state_ = CONN_CGI_READING;
				return;
			} else {
				// Write error - generate error response
				if (event_source_) event_source_->del_fd(cgi_stdin_fd_);
				close(cgi_stdin_fd_);
				cgi_stdin_fd_ = -1;
				generate_error_response(502, "CGI stdin write error");
				transition_to_writing();
				return;
			}
		}
	}
	
	// All body written - close stdin and transition to reading
	if (event_source_) event_source_->del_fd(cgi_stdin_fd_);
	close(cgi_stdin_fd_);
	cgi_stdin_fd_ = -1;
	state_ = CONN_CGI_READING;
}

void Connection::handle_cgi_read() {
	// Read CGI stdout non-blocking
	if (cgi_stdout_fd_ < 0) {
		// stdout closed or not set - error
		generate_error_response(502, "CGI stdout not available");
		transition_to_writing();
		return;
	}
	
	// Read chunks until EAGAIN or EOF
	char buffer[4096];
	while (true) {
		ssize_t n = read(cgi_stdout_fd_, buffer, sizeof(buffer));
		
		if (n > 0) {
			// Data received - accumulate
			cgi_output_.append(buffer, static_cast<size_t>(n));
			touch();  // Update activity
			
			// Check output size limit (prevent memory exhaustion)
			if (cgi_output_.size() > 10 * 1024 * 1024) { // 10MB limit
				if (event_source_) event_source_->del_fd(cgi_stdout_fd_);
				close(cgi_stdout_fd_);
				cgi_stdout_fd_ = -1;
				generate_error_response(502, "CGI output too large");
				transition_to_writing();
				return;
			}
		} else if (n == 0) {
			// EOF - CGI finished, parse output
			if (event_source_) event_source_->del_fd(cgi_stdout_fd_);
			close(cgi_stdout_fd_);
			cgi_stdout_fd_ = -1;
			parse_cgi_output();
			return;
		} else {
			// n < 0
			if (errno == EAGAIN || errno == EWOULDBLOCK) {
				// Would block - wait for next EPOLLIN
				return;
			} else {
				// Read error
				if (event_source_) event_source_->del_fd(cgi_stdout_fd_);
				close(cgi_stdout_fd_);
				cgi_stdout_fd_ = -1;
				generate_error_response(502, "CGI stdout read error");
				transition_to_writing();
				return;
			}
		}
	}
}

void Connection::parse_cgi_output() {
	// Parse CGI output: headers until \r\n\r\n or \n\n, then body
	
	// Find header/body separator
	size_t header_end = cgi_output_.find("\r\n\r\n");
	size_t header_len;
	if (header_end != std::string::npos) {
		header_len = header_end + 4;
	} else {
		header_end = cgi_output_.find("\n\n");
		if (header_end != std::string::npos) {
			header_len = header_end + 2;
		} else {
			// No separator - treat all as body with default status
			// Store body for streaming
			cgi_response_body_ = cgi_output_;
			cgi_response_body_sent_ = 0;
			
			// Build headers-only response
			response_.set_status(200);
			response_.set_header("Content-Type", "text/html");
			response_.set_content_length(cgi_response_body_.size());
			
			// Serialize headers only to output buffer
			std::string serialized = response_.serialize_head();
			if (serialized.size() > sizeof(output_buffer_)) {
				generate_error_response(500, "Response headers too large");
			} else {
				std::memcpy(output_buffer_, serialized.c_str(), serialized.size());
				output_filled_ = serialized.size();
				output_sent_ = 0;
			}
			transition_to_writing();
			return;
		}
	}
	
	// Extract header section
	std::string header_section = cgi_output_.substr(0, header_end);
	std::string body = cgi_output_.substr(header_len);
	
	// Parse headers line by line
	int status = 200;  // Default status
	std::map<std::string, std::string> headers;
	bool found_valid_header = false;
	
	std::istringstream iss(header_section);
	std::string line;
	while (std::getline(iss, line)) {
		// Trim \r if present
		if (!line.empty() && line[line.size() - 1] == '\r') {
			line = line.substr(0, line.size() - 1);
		}
		
		if (line.empty()) {
			continue;
		}
		
		// Parse "Name: Value"
		size_t colon = line.find(':');
		if (colon == std::string::npos) {
			// Invalid header line - CGI output is malformed
			continue;
		}
		
		std::string name = line.substr(0, colon);
		std::string value = line.substr(colon + 1);
		
		// Trim leading space from value
		if (!value.empty() && value[0] == ' ') {
			value = value.substr(1);
		}
		
		// Mark that we found at least one valid header
		found_valid_header = true;
		
		// Special handling for Status header
		if (name == "Status") {
			std::istringstream status_stream(value);
			status_stream >> status;
		} else {
			headers[name] = value;
		}
	}
	
	// Validate CGI output: must have at least Content-Type or Status header
	if (!found_valid_header) {
		// No valid headers found - malformed CGI output
		generate_error_response(502, "CGI produced invalid headers");
		transition_to_writing();
		return;
	}
	
	// Store body for streaming (supports large CGI output)
	cgi_response_body_ = body;
	cgi_response_body_sent_ = 0;
	
	// Build response with headers only
	response_.set_status(status);
	
	// Copy CGI headers to response
	for (std::map<std::string, std::string>::const_iterator it = headers.begin();
	     it != headers.end(); ++it) {
		response_.set_header(it->first, it->second);
	}
	
	// Ensure Content-Length is set for the body
	if (!response_.has_header("Content-Length")) {
		response_.set_content_length(cgi_response_body_.size());
	}
	
	// Serialize headers only to output buffer (body will be streamed)
	std::string serialized = response_.serialize_head();
	if (serialized.size() > sizeof(output_buffer_)) {
		generate_error_response(500, "Response headers too large");
	} else {
		std::memcpy(output_buffer_, serialized.c_str(), serialized.size());
		output_filled_ = serialized.size();
		output_sent_ = 0;
	}
	
	transition_to_writing();
}

void Connection::reap_cgi_process() {
	// Non-blocking waitpid to reap zombie CGI process
	if (cgi_pid_ <= 0) {
		return;  // No CGI process
	}
	
	int status;
	pid_t result = waitpid(cgi_pid_, &status, WNOHANG);
	
	if (result > 0) {
		// Process exited - prevent zombie
		cgi_pid_ = 0;
		
		// Check exit status for debugging (exit code/signal not typically used per CGI spec)
		// CGI output takes precedence - valid output is returned even with non-zero exit
		if (WIFEXITED(status)) {
			// Normal exit - WEXITSTATUS(status) contains exit code
			// Non-zero exit with no output would trigger 502 in parse_cgi_output()
		} else if (WIFSIGNALED(status)) {
			// Killed by signal - WTERMSIG(status) contains signal number
			// Abnormal termination with no output triggers 502 in parse_cgi_output()
		}
	} else if (result < 0) {
		// waitpid error (ECHILD means no such process - already reaped)
		if (errno == ECHILD) {
			cgi_pid_ = 0;
		}
	}
	// result == 0 means child still running
}

void Connection::dispatch_request() {
	// Step 13: Router dispatch
	if (router_ == NULL) {
		generate_error_response(500, "Router not configured");
		transition_to_writing();
		return;
	}
	
	// Route request and generate response
	if (!router_->route(request_, response_, *this)) {
		// Router returned false - response contains error
		// response_ already populated by router with error details
	}
	
	// Check if handler initiated async operation (CGI)
	if (state_ == CONN_CGI_WRITING || state_ == CONN_CGI_READING) {
		// CGI handler has set up async processing
		// Don't transition to writing - CGI events will handle it
		return;
	}
	
	// Serialize response to output buffer
	// For HEAD requests, omit body but keep Content-Length header
	std::string serialized = (request_.method == http::HEAD) 
		? response_.serialize_head() 
		: response_.serialize();
	size_t len = serialized.size();
	if (len > sizeof(output_buffer_)) {
		// Response too large for buffer
		generate_error_response(500, "Response buffer overflow");
		transition_to_writing();
		return;
	}
	
	std::memcpy(output_buffer_, serialized.c_str(), len);
	output_filled_ = len;
	output_sent_ = 0;
	transition_to_writing();
}

void Connection::generate_error_response(int status_code, const std::string& message) {
	// Generate error response using Response model
	response_ = http::Response::error(status_code, message);
	
	// Serialize to output buffer (omit body for HEAD)
	std::string serialized = (request_.method == http::HEAD) 
		? response_.serialize_head() 
		: response_.serialize();
	size_t len = serialized.size();
	
	if (len > sizeof(output_buffer_)) {
		// Response too large - truncate or use minimal response
		// This should not happen with error pages, but be defensive
		const char* minimal = "HTTP/1.0 500 Internal Server Error\r\n"
		                      "Connection: close\r\n\r\n";
		len = std::strlen(minimal);
		std::memcpy(output_buffer_, minimal, len);
	} else {
		std::memcpy(output_buffer_, serialized.c_str(), len);
	}
	
	output_filled_ = len;
	output_sent_ = 0;
}

void Connection::handle_timeout(time_t now) {
	// Timeout handling based on state
	(void)now;
	
	// If CGI timeout, kill the process
	if (state_ == CONN_CGI_WRITING || state_ == CONN_CGI_READING) {
		if (cgi_pid_ > 0) {
			kill(cgi_pid_, SIGKILL);  // Force kill
			reap_cgi_process();       // Reap immediately
			cgi_pid_ = 0;  // Mark as reaped
		}
		
		// Remove CGI pipes from epoll before closing
		if (cgi_stdin_fd_ >= 0) {
			if (event_source_) event_source_->del_fd(cgi_stdin_fd_);
			close(cgi_stdin_fd_);
			cgi_stdin_fd_ = -1;
		}
		if (cgi_stdout_fd_ >= 0) {
			if (event_source_) event_source_->del_fd(cgi_stdout_fd_);
			close(cgi_stdout_fd_);
			cgi_stdout_fd_ = -1;
		}
		
		// Generate 504 Gateway Timeout
		generate_error_response(504, "CGI script timeout");
		transition_to_writing();
		return;
	}
	
	// Other timeouts - release connection back to pool
	// request_release() handles: del_fd from epoll, close fd via reset(), mark slot available
	TRACE_CONN(fd_, "TIMEOUT", "releasing to pool");
	request_release();
}

bool Connection::is_timed_out(time_t now) const {
	// State-based timeout checking using configuration
	if (!time_source_ || !timeout_config_) {
		return false;
	}
	
	// Select timeout based on connection state
	time_t timeout;
	time_t reference_time = last_activity_;
	
	switch (state_) {
		case CONN_READING_REQUEST:
			timeout = timeout_config_->request_timeout;
			break;
		case CONN_PROCESSING:
			timeout = timeout_config_->request_timeout;
			break;
		case CONN_CGI_WRITING:
		case CONN_CGI_READING:
			// Use CGI timeout with cgi_start_time as reference
			timeout = timeout_config_->cgi_timeout;
			reference_time = cgi_start_time_;
			break;
		case CONN_WRITING_RESPONSE:
			timeout = timeout_config_->request_timeout;
			break;
		case CONN_DRAINING:
			timeout = timeout_config_->drain_timeout;
			// Use drain_start_ as reference if set, else last_activity_
			if (drain_start_ > 0) {
				reference_time = drain_start_;
			}
			break;
		default:
			return false;  // CLOSED or invalid state
	}
	
	time_t elapsed = now - reference_time;
	
	// Debug: log timeout check details
	if (elapsed > timeout) {
		TRACE_INT2("Conn", "TIMEOUT: now=", static_cast<int>(now), static_cast<int>(reference_time));
		TRACE_INT2("Conn", "TIMEOUT: elapsed=", static_cast<int>(elapsed), static_cast<int>(timeout));
	}
	
	return elapsed > timeout;
}

void Connection::register_cgi_pipes(int stdin_fd, int stdout_fd) {
	// Register CGI pipes with epoll for async I/O
	// stdin_fd: EPOLLOUT (write request body)
	// stdout_fd: EPOLLIN (read CGI output)
	// Connection handles events via handle_event()
	
	if (!event_source_) {
		return;  // No event source - cannot register
	}
	
	// Register stdout for reading (always needed)
	if (stdout_fd >= 0) {
		event_source_->add_fd(stdout_fd, EPOLLIN | EPOLLET, this);
	}
	
	// Register stdin for writing (only if body to send)
	if (stdin_fd >= 0) {
		event_source_->add_fd(stdin_fd, EPOLLOUT | EPOLLET, this);
	}
	
	// CRITICAL: Edge-triggered race condition mitigation
	// The CGI script may finish before we return to epoll_wait().
	// If data is in the pipe buffer but we missed the edge event,
	// we'll never be notified. Do an initial read attempt.
	if (stdout_fd >= 0 && state_ == CONN_CGI_READING) {
		handle_cgi_read();
	}
}

} // namespace server
