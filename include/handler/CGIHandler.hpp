#ifndef HANDLER_CGIHANDLER_HPP
#define HANDLER_CGIHANDLER_HPP

#include "handler/Handler.hpp"
#include <string>
#include <vector>
#include <sys/types.h>

namespace handler {

/**
 * CGIHandler: Execute CGI scripts according to CGI/1.1 specification.
 * 
 * Key Features:
 * - Shebang parsing (execve doesn't handle scripts directly)
 * - Bidirectional pipe setup (stdin/stdout)
 * - Environment variable construction per CGI spec
 * - Non-blocking I/O with epoll integration
 * - Timeout enforcement (30s default)
 * - Process cleanup via waitpid
 * 
 * Design: Handler owns CGI child process lifecycle.
 */
class CGIHandler : public Handler {
public:
	CGIHandler();
	~CGIHandler();
	
	/**
	 * Process CGI request.
	 * 
	 * Algorithm:
	 * 1. Parse shebang from script (first 512 bytes)
	 * 2. Create bidirectional pipes
	 * 3. fork() child process
	 * 4. Child: dup2 pipes, execve interpreter
	 * 5. Parent: Register pipes with epoll, track pid
	 * 
	 * Returns true if CGI launched successfully (async).
	 * Connection state transitions to CGI_WRITING/CGI_READING.
	 */
	virtual bool process(const http::Request& request,
	                     const config::RouteConfig& route,
	                     http::Response& response,
	                     server::Connection& connection);
	
	virtual bool corresponds(const http::Request& request) const;

private:
	// Environment construction
	std::vector<std::string> build_environment(
		const http::Request& request,
		const config::RouteConfig& route,
		const std::string& script_path,
		const std::string& peer_addr) const;
	
	// Path resolution
	std::string resolve_script_path(const http::Request& request,
	                                const config::RouteConfig& route) const;
	
	// Disable copy
	CGIHandler(const CGIHandler&);
	CGIHandler& operator=(const CGIHandler&);
};

} // namespace handler

#endif // HANDLER_CGIHANDLER_HPP
