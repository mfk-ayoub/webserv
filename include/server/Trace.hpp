#ifndef SERVER_TRACE_HPP
#define SERVER_TRACE_HPP

#include <fstream>
#include <string>
#include <ctime>
#include <sstream>

namespace server {

// Simple file-based tracer for debugging concurrency issues
// Writes to /tmp/webserv_trace.log
// Thread-safe in single-threaded context (our server model)

class Trace {
public:
	static void init() {
		std::ofstream ofs("/tmp/webserv_trace.log", std::ios::trunc);
		ofs << "=== Webserv Trace Started ===" << std::endl;
		ofs.close();
	}
	
	static void log(const char* component, const char* msg) {
		std::ofstream ofs("/tmp/webserv_trace.log", std::ios::app);
		if (ofs.is_open()) {
			ofs << "[" << component << "] " << msg << std::endl;
			ofs.close();
		}
	}
	
	static void log(const char* component, const std::string& msg) {
		log(component, msg.c_str());
	}
	
	// Log with integer value
	static void log_int(const char* component, const char* msg, int val) {
		std::ostringstream oss;
		oss << msg << val;
		log(component, oss.str());
	}
	
	// Log with two integer values
	static void log_int2(const char* component, const char* msg, int val1, int val2) {
		std::ostringstream oss;
		oss << msg << val1 << ", " << val2;
		log(component, oss.str());
	}
	
	// Log pool status
	static void log_pool(const char* action, int fd, size_t active, size_t capacity) {
		std::ostringstream oss;
		oss << action << " fd=" << fd << " (active=" << active << "/" << capacity << ")";
		log("Pool", oss.str());
	}
	
	// Log connection state
	static void log_conn(int fd, const char* from_state, const char* to_state) {
		std::ostringstream oss;
		oss << "fd=" << fd << " " << from_state << " -> " << to_state;
		log("Conn", oss.str());
	}
};

// Macros for easy enable/disable
// Set to 1 to enable trace logging to /tmp/webserv_trace.log
#ifndef TRACE_ENABLED
#define TRACE_ENABLED 0
#endif

#if TRACE_ENABLED
	#define TRACE_INIT() server::Trace::init()
	#define TRACE(comp, msg) server::Trace::log(comp, msg)
	#define TRACE_INT(comp, msg, val) server::Trace::log_int(comp, msg, val)
	#define TRACE_INT2(comp, msg, v1, v2) server::Trace::log_int2(comp, msg, v1, v2)
	#define TRACE_POOL(action, fd, active, cap) server::Trace::log_pool(action, fd, active, cap)
	#define TRACE_CONN(fd, from, to) server::Trace::log_conn(fd, from, to)
#else
	#define TRACE_INIT()
	#define TRACE(comp, msg)
	#define TRACE_INT(comp, msg, val)
	#define TRACE_INT2(comp, msg, v1, v2)
	#define TRACE_POOL(action, fd, active, cap)
	#define TRACE_CONN(fd, from, to)
#endif

} // namespace server

#endif // SERVER_TRACE_HPP
