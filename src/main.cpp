/**
 * main.cpp - Entry point for webserv HTTP/1.0 server
 * 
 * Responsibilities:
 * - Parse command-line arguments (config file path)
 * - Load and validate TOML configuration
 * - Initialize server infrastructure (EventSource, ConnectionPool)
 * - Set up signal handlers (SIGINT, SIGTERM for graceful shutdown)
 * - Run main event loop
 * - Handle cleanup on shutdown
 */

#include "config/Config.hpp"
#include "config/Parser.hpp"
#include "server/Server.hpp"
#include "server/EventSource.hpp"
#include "server/ConnectionPool.hpp"
#include "server/TimeSource.hpp"
#include "server/Trace.hpp"
#include <iostream>
#include <fstream>
#include <csignal>
#include <cstdlib>
#include <cerrno>
#include <cstring>

// Global event source for signal handling
static server::EventSource* g_event_source = 0;

// Signal handler for graceful shutdown
static void signal_handler(int signum) {
	if (g_event_source) {
		g_event_source->shutdown();
	}
	(void)signum;
}

// Print usage message
static void print_usage(const char* program_name) {
	std::cerr << "Usage: " << program_name << " <configuration_file>" << std::endl;
	std::cerr << "Example: " << program_name << " config/webserv.toml" << std::endl;
}

// Load configuration from TOML file
static bool load_config_file(const char* path, config::GlobalConfig& cfg) {
	// Open file
	std::ifstream file(path);
	if (!file.is_open()) {
		std::cerr << "Error: Cannot open config file: " << path << std::endl;
		std::cerr << "Reason: " << std::strerror(errno) << std::endl;
		return false;
	}
	
	// Read entire file into string
	std::string content;
	std::string line;
	while (std::getline(file, line)) {
		content += line;
		content += '\n';
	}
	file.close();
	
	// Parse TOML
	parser::InputStream input(content.c_str(), content.size());
	config::Parser parser;
	parser::ParseResult<config::Document> result = parser.parse(input);
	
	if (result.is_invalid()) {
		std::cerr << "Error: Failed to parse config file: " << path << std::endl;
		std::cerr << "Parse error: " << result.error_message() << std::endl;
		return false;
	}
	
	if (result.is_partial()) {
		std::cerr << "Error: Incomplete config file: " << path << std::endl;
		return false;
	}
	
	// Load GlobalConfig from Document
	try {
		cfg = config::load_config(result.value());
	} catch (const std::exception& e) {
		std::cerr << "Error: Configuration validation failed" << std::endl;
		std::cerr << "Reason: " << e.what() << std::endl;
		return false;
	}
	
	return true;
}

int main(int argc, char* argv[]) {
	// Parse arguments
	if (argc != 2) {
		print_usage(argc > 0 ? argv[0] : "webserv");
		return 1;
	}
	
	const char* config_path = argv[1];
	
	// Initialize tracing
	TRACE_INIT();
	TRACE("Main", "=== Webserv starting ===");
	
	std::cout << "\n";
	std::cout << "╔═══════════════════════════════════════╗" << std::endl;
	std::cout << "║        webserv - HTTP/1.0 Server      ║" << std::endl;
	std::cout << "╚═══════════════════════════════════════╝" << std::endl;
	std::cout << std::endl;
	
	// Load configuration
	std::cout << "[config] Loading: " << config_path << std::endl;
	config::GlobalConfig cfg;
	if (!load_config_file(config_path, cfg)) {
		return 1;
	}
	std::cout << "[config] OK - " << cfg.servers.size() << " server block(s)" << std::endl;
	
	// Initialize infrastructure
	server::EventSource event_source;
	
	// Create connection pool with timeout config derived from server settings
	// CRITICAL: Use EventSource's TimeSource for consistent time across all components
	// The EventSource updates its clock each epoll_wait cycle, ensuring timeout
	// calculations use the same time reference as the event loop.
	// Use the minimum timeout from all servers for consistency
	server::Connection::TimeoutConfig timeout_cfg;
	timeout_cfg.request_timeout = 30;  // Default 30s
	timeout_cfg.cgi_timeout = 30;  // Default 30s CGI timeout
	for (std::size_t i = 0; i < cfg.servers.size(); ++i) {
		if (cfg.servers[i].timeout > 0 && cfg.servers[i].timeout < timeout_cfg.request_timeout) {
			timeout_cfg.request_timeout = cfg.servers[i].timeout;
			timeout_cfg.cgi_timeout = cfg.servers[i].timeout;  // Use same for CGI
		}
	}
	
	std::cout << "[pool]   Max connections: " << cfg.max_connections << std::endl;
	server::ConnectionPool pool(cfg.max_connections, &event_source.time_source(), &event_source, timeout_cfg);
	
	// Setup signal handlers for graceful shutdown
	g_event_source = &event_source;
	std::signal(SIGINT, signal_handler);
	std::signal(SIGTERM, signal_handler);
	
	// Create server instance (handles all server blocks)
	server::Server* srv = NULL;
	try {
		srv = new server::Server(cfg, event_source, pool);
		
		// Display listen addresses
		std::cout << std::endl;
		std::cout << "[listen] Binding addresses:" << std::endl;
		for (std::size_t i = 0; i < cfg.servers.size(); ++i) {
			for (std::size_t j = 0; j < cfg.servers[i].listen.size(); ++j) {
				std::cout << "         → " << cfg.servers[i].listen[j] << std::endl;
			}
		}
	} catch (const std::exception& e) {
		std::cerr << "Error: Failed to initialize servers" << std::endl;
		std::cerr << "Reason: " << e.what() << std::endl;
		delete srv;
		return 1;
	}
	
	std::cout << std::endl;
	std::cout << "Server ready and going" << std::endl;
	std::cout << "  Press Ctrl+C to shutdown\n" << std::endl;
	
	// Main event loop with exception handling
	try {
		event_source.run();
	} catch (const std::exception& e) {
		std::cerr << "\n[FATAL] Exception in event loop: " << e.what() << std::endl;
		// Cleanup and exit
		delete srv;
		return 1;
	} catch (...) {
		std::cerr << "\n[FATAL] Unknown exception in event loop" << std::endl;
		delete srv;
		return 1;
	}
	
	// Graceful shutdown
	std::cout << "\nShutting down..." << std::endl;
	
	// Cleanup server
	delete srv;
	
	std::cout << "Goodbye" << std::endl;
	
	return 0;
}
