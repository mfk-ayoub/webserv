#include "handler/CGIHandler.hpp"
#include "server/Connection.hpp"
#include "server/Trace.hpp"
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <cerrno>
#include <cstdlib>
#include <sstream>

namespace handler {

CGIHandler::CGIHandler() {
}

CGIHandler::~CGIHandler() {
}

bool CGIHandler::corresponds(const http::Request& request) const {
	(void)request;
	return true; // CGI handler accepts all requests if route has cgi_enabled
}

bool CGIHandler::process(const http::Request& request,
                         const config::RouteConfig& route,
                         http::Response& response,
                         server::Connection& connection) {
	
	// 1. Resolve script path
	std::string script_path = resolve_script_path(request, route);
	TRACE("CGI", (std::string("Resolved script path: ") + script_path).c_str());
	if (script_path.empty()) {
		response = http::Response::error(404, "Script not found");
		return false;
	}
	
	// 2. Check script exists
	if (access(script_path.c_str(), F_OK) != 0) {
		TRACE("CGI", (std::string("Script not found: ") + script_path).c_str());
		response = http::Response::error(404, "Script not found");
		return false;
	}
	
	// 2b. Check if path is a directory (cannot execute a directory)
	struct stat st;
	if (stat(script_path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
		TRACE("CGI", (std::string("Path is a directory, not a script: ") + script_path).c_str());
		response = http::Response::error(403, "Forbidden: Cannot execute directory");
		return false;
	}
	
	// 3. Check script is readable
	if (access(script_path.c_str(), R_OK) != 0) {
		response = http::Response::error(403, "Script not accessible");
		return false;
	}
	
	// 4. Determine interpreter
	// CRITICAL: Following standard web server practice (Nginx/Apache)
	// Use config-based mapping ONLY - no shebang parsing
	// The kernel handles shebang if script is executable and no handler specified
	std::string interpreter;
	
	if (!route.cgi_handler.empty()) {
		// Config mapping: explicit handler specified for this route
		interpreter = route.cgi_handler;
		
		// Verify interpreter exists and is executable
		if (access(interpreter.c_str(), X_OK) != 0) {
			response = http::Response::error(500, "CGI handler not executable");
			return false;
		}
	} else {
		// No handler configured - script must be executable (kernel will handle shebang)
		if (access(script_path.c_str(), X_OK) != 0) {
			response = http::Response::error(500, "Script not executable (no handler configured)");
			return false;
		}
		// interpreter stays empty - will execve() script directly
	}
	
	// 6. Create pipes for stdin/stdout with FD_CLOEXEC
	int pipe_stdin[2] = {-1, -1};
	int pipe_stdout[2] = {-1, -1};
	
	if (pipe(pipe_stdin) < 0) {
		response = http::Response::error(500, "Failed to create stdin pipe");
		return false;
	}
	if (pipe(pipe_stdout) < 0) {
		close(pipe_stdin[0]);
		close(pipe_stdin[1]);
		response = http::Response::error(500, "Failed to create stdout pipe");
		return false;
	}
	
	// Set FD_CLOEXEC atomically on all pipe FDs
	fcntl(pipe_stdin[0], F_SETFD, FD_CLOEXEC);
	fcntl(pipe_stdin[1], F_SETFD, FD_CLOEXEC);
	fcntl(pipe_stdout[0], F_SETFD, FD_CLOEXEC);
	fcntl(pipe_stdout[1], F_SETFD, FD_CLOEXEC);
	
	// 6. Fork child process
	pid_t pid = fork();
	
	if (pid < 0) {
		// Fork failed
		close(pipe_stdin[0]);
		close(pipe_stdin[1]);
		close(pipe_stdout[0]);
		close(pipe_stdout[1]);
		response = http::Response::error(500, "Fork failed");
		return false;
	}
	
	if (pid == 0) {
		// Child process
		
		// Close parent ends
		close(pipe_stdin[1]);
		close(pipe_stdout[0]);
		
		// Redirect stdin/stdout
		if (dup2(pipe_stdin[0], STDIN_FILENO) < 0 ||
		    dup2(pipe_stdout[1], STDOUT_FILENO) < 0) {
			std::exit(1);
		}
		
		// Close original pipe fds (they're now dup2'd to stdin/stdout)
		close(pipe_stdin[0]);
		close(pipe_stdout[1]);
		
		// Defense-in-depth: Close any stray FDs >=3
		// Note: All FDs should already have FD_CLOEXEC set atomically at creation,
		// but this provides an extra safety net for any missed FDs.
		// We scan up to a reasonable limit (256) as a compromise.
		for (int fd = 3; fd < 256; ++fd) {
			close(fd); // Harmless if already closed
		}
		
		// Change to script directory and use just the filename
		std::string script_name = script_path;
		size_t last_slash = script_path.find_last_of('/');
		if (last_slash != std::string::npos) {
			std::string script_dir = script_path.substr(0, last_slash);
			script_name = script_path.substr(last_slash + 1);
			if (chdir(script_dir.c_str()) < 0) {
				std::exit(1);
			}
		}
		// Now script_name is just "test.sh" and we're in www/cgi-bin
		
		// Build environment
		std::vector<std::string> env_strings = build_environment(
			request, route, script_path, connection.peer_ip_string());
		
		// Convert to char* array
		std::vector<char*> envp;
		envp.reserve(env_strings.size() + 1);
		for (size_t i = 0; i < env_strings.size(); ++i) {
			envp.push_back(const_cast<char*>(env_strings[i].c_str()));
		}
		envp.push_back(NULL);
		
		// Build argv using script_name (just filename, since we chdir'd to directory)
		std::vector<std::string> argv_strings;
		std::vector<char*> argv;
		
		if (!interpreter.empty()) {
			// Config handler specified: execve(interpreter, [interpreter, script], env)
			argv_strings.push_back(interpreter);
			argv_strings.push_back(std::string("./") + script_name);
		} else {
			// No handler: execve(script, [script], env)  - kernel handles shebang
			argv_strings.push_back(std::string("./") + script_name);
		}
		
		argv.reserve(argv_strings.size() + 1);
		for (size_t i = 0; i < argv_strings.size(); ++i) {
			argv.push_back(const_cast<char*>(argv_strings[i].c_str()));
		}
		argv.push_back(NULL);
		
		// Execute
		if (!interpreter.empty()) {
			execve(interpreter.c_str(), &argv[0], &envp[0]);
		} else {
			std::string exec_path = std::string("./") + script_name;
			execve(exec_path.c_str(), &argv[0], &envp[0]);
		}
		
		// execve failed
		std::exit(1);
	}
	
	// Parent process - CGI launched successfully
	
	// Close child ends
	close(pipe_stdin[0]);
	close(pipe_stdout[1]);
	
	// Set non-blocking on parent ends
	fcntl(pipe_stdin[1], F_SETFL, O_NONBLOCK);
	fcntl(pipe_stdout[0], F_SETFL, O_NONBLOCK);
	
	// Hand off control to Connection for async I/O
	connection.setup_cgi_process(pipe_stdin[1], pipe_stdout[0], pid);
	
	// Transition to CGI_WRITING if we have body to send, otherwise CGI_READING
	if (!request.body.empty()) {
		connection.set_state(server::CONN_CGI_WRITING);
		// Register stdin for writing (EPOLLOUT), stdout for reading (EPOLLIN)
		// Connection will handle events via handle_event()
		connection.register_cgi_pipes(pipe_stdin[1], pipe_stdout[0]);
	} else {
		// No body - close stdin immediately and read output
		close(pipe_stdin[1]);
		connection.setup_cgi_process(-1, pipe_stdout[0], pid); // Update stdin to -1
		connection.set_state(server::CONN_CGI_READING);
		// Register only stdout for reading
		connection.register_cgi_pipes(-1, pipe_stdout[0]);
	}
	
	return true; // Async processing started
}

std::vector<std::string> CGIHandler::build_environment(
	const http::Request& request,
	const config::RouteConfig& route,
	const std::string& script_path,
	const std::string& peer_addr) const {
	
	std::vector<std::string> env;
	
	// REQUEST_METHOD
	std::string method;
	switch (request.method) {
		case http::GET: method = "GET"; break;
		case http::POST: method = "POST"; break;
		case http::DELETE: method = "DELETE"; break;
		default: method = "GET"; break;
	}
	env.push_back("REQUEST_METHOD=" + method);
	
	// QUERY_STRING
	std::string path_str = request.path.to_string();
	size_t query_start = path_str.find('?');
	if (query_start != std::string::npos) {
		env.push_back("QUERY_STRING=" + path_str.substr(query_start + 1));
	} else {
		env.push_back("QUERY_STRING=");
	}
	
	// CONTENT_LENGTH
	if (request.has_header("content-length")) {
		env.push_back("CONTENT_LENGTH=" + request.get_header("content-length"));
	} else {
		env.push_back("CONTENT_LENGTH=");
	}
	
	// CONTENT_TYPE
	if (request.has_header("content-type")) {
		env.push_back("CONTENT_TYPE=" + request.get_header("content-type"));
	} else {
		env.push_back("CONTENT_TYPE=");
	}
	
	// SCRIPT_NAME (relative to server root)
	env.push_back("SCRIPT_NAME=" + request.path.to_string());
	
	// SCRIPT_FILENAME (absolute path)
	env.push_back("SCRIPT_FILENAME=" + script_path);
	
	// PATH_INFO (extra path after script)
	env.push_back("PATH_INFO=");
	
	// SERVER_PROTOCOL
	env.push_back("SERVER_PROTOCOL=HTTP/1.0");
	
	// SERVER_NAME and SERVER_PORT from Host header
	std::string host_header = request.get_header("host");
	std::string server_name = "localhost";
	std::string port = "80";  // Default HTTP port
	
	if (!host_header.empty()) {
		size_t colon = host_header.find(':');
		if (colon != std::string::npos) {
			server_name = host_header.substr(0, colon);
			port = host_header.substr(colon + 1);
		} else {
			server_name = host_header;
		}
	}
	env.push_back("SERVER_NAME=" + server_name);
	env.push_back("SERVER_PORT=" + port);
	
	// REMOTE_ADDR
	env.push_back("REMOTE_ADDR=" + peer_addr);
	
	// HTTP_* headers (convert request headers)
	std::map<std::string, std::string>::const_iterator it;
	for (it = request.headers.begin(); it != request.headers.end(); ++it) {
		std::string name = it->first;
		
		// Convert to uppercase, replace - with _
		for (size_t i = 0; i < name.size(); ++i) {
			if (name[i] == '-') {
				name[i] = '_';
			} else {
				name[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[i])));
			}
		}
		
		// Skip Content-Length and Content-Type (already added)
		if (name == "CONTENT_LENGTH" || name == "CONTENT_TYPE") {
			continue;
		}
		
		env.push_back("HTTP_" + name + "=" + it->second);
	}
	
	// PATH (for finding executables)
	env.push_back("PATH=/usr/local/bin:/usr/bin:/bin");
	
	(void)route; // Not used in environment currently
	
	return env;
}

std::string CGIHandler::resolve_script_path(
	const http::Request& request,
	const config::RouteConfig& route) const {
	
	std::string path = request.path.to_string();
	
	// Strip query string
	size_t query = path.find('?');
	if (query != std::string::npos) {
		path = path.substr(0, query);
	}
	
	// If cgi_script is set, use it directly
	if (!route.cgi_script.empty()) {
		return route.root + "/" + route.cgi_script;
	}
	
	// NGINX root semantics: script_path = root + request_path
	// Request /cgi-bin/test.sh with root=www → www/cgi-bin/test.sh
	return route.root + path;
}

} // namespace handler
