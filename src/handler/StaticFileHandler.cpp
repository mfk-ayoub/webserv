#include "handler/StaticFileHandler.hpp"
#include "server/Connection.hpp"
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <cerrno>
#include <cstring>
#include <sstream>
#include <algorithm>
#include <vector>

namespace handler {

// Helper structure for directory listing sorting
struct DirEntry {
	std::string name;
	bool is_dir;
	
	DirEntry(const std::string& n, bool d) : name(n), is_dir(d) {}
};

StaticFileHandler::StaticFileHandler() {
}

StaticFileHandler::~StaticFileHandler() {
}

bool StaticFileHandler::process(const http::Request& request,
                                const config::RouteConfig& route,
                                http::Response& response,
                                server::Connection& connection) {
	std::string request_path = request.path.to_string();
	std::string file_path;
	
	// Path construction semantics:
	// - If upload_dir is set: serve from upload_dir with alias-style path stripping
	//   This allows GET/DELETE on uploaded files from the same route as POST
	// - Otherwise: NGINX root-style (root + full path)
	if (!route.upload_dir.empty()) {
		// Alias semantics: file_path = upload_dir + (request_path - route_prefix)
		// Example: path="/upload/file.txt", route_prefix="/upload", upload_dir="./uploads"
		//          → file_path = "./uploads/file.txt"
		std::string relative_path = request_path;
		if (request_path.size() > route.path.size() &&
		    request_path.substr(0, route.path.size()) == route.path) {
			relative_path = request_path.substr(route.path.size());
		} else if (request_path == route.path) {
			relative_path = "/";
		}
		file_path = route.upload_dir + relative_path;
	} else {
		// NGINX root semantics: file_path = root + request_path
		// Request /cgi-bin/test.sh with root=www → www/cgi-bin/test.sh
		file_path = route.root + request_path;
	}
	
	// Normalize path (collapse . and ..)
	std::string normalized = normalize_path(file_path);
	
	// Security: Validate path stays within appropriate directory
	std::string safe_root = route.upload_dir.empty() ? route.root : route.upload_dir;
	if (!is_safe_path(normalized, safe_root)) {
		response = http::Response::error(403, "Forbidden: Path escape attempt");
		return false;
	}
	
	// Handle DELETE method
	if (request.method == http::DELETE) {
		// Check file exists
		if (!file_exists(normalized)) {
			response = http::Response::error(404, "Not Found");
			return false;
		}
		
		// Prevent deletion of directories
		if (is_directory(normalized)) {
			response = http::Response::error(403, "Forbidden: Cannot delete directories");
			return false;
		}
		
		// Delete file using unlink()
		if (unlink(normalized.c_str()) != 0) {
			// Deletion failed - check error
			if (errno == EACCES || errno == EPERM) {
				response = http::Response::error(403, "Forbidden: Permission denied");
			} else {
				response = http::Response::error(500, "Internal Server Error: Delete failed");
			}
			return false;
		}
		
		// Success - return 204 No Content
		response.set_status(204);
		response.set_body("");
		return true;
	}
	
	// Check file exists and is readable (GET/POST)
	if (!file_exists(normalized)) {
		response = http::Response::error(404, "Not Found");
		return false;
	}
	
	// Check if readable before proceeding
	if (!is_readable(normalized) && !is_directory(normalized)) {
		response = http::Response::error(403, "Forbidden: Permission denied");
		return false;
	}
	
	// Check if directory
	if (is_directory(normalized)) {
		// For upload/CGI routes, directories are forbidden UNLESS explicitly enabled
		// via directory_listing flag. This allows browsing uploaded files if desired.
		bool is_static_route = route.upload_dir.empty() && !route.cgi_enabled;
		
		if (!is_static_route && !route.directory_listing) {
			// Non-static route without explicit directory_listing: forbidden
			response = http::Response::error(403, "Forbidden");
			return false;
		}
		
		// Static route: try index file first (unless index is disabled with ".")
		// Sentinel "." means index is explicitly disabled → force autoindex
		bool index_disabled = (route.index == ".");
		std::string index_path;
		
		if (!index_disabled) {
			index_path = normalized;
			if (index_path[index_path.size() - 1] != '/') {
				index_path += '/';
			}
			index_path += route.index;
		}
		
		if (!index_disabled && file_exists(index_path) && !is_directory(index_path)) {
			// Serve index file
			normalized = index_path;
		} else if (route.directory_listing) {
			// Generate directory listing (autoindex enabled)
			serve_directory_listing(normalized, request.path.to_string(), response);
			return true;
		} else {
			response = http::Response::error(403, "Forbidden: Directory listing disabled");
			return false;
		}
	}
	
	// Get file size
	size_t file_size = get_file_size(normalized);
	
	// Determine Content-Type
	std::string content_type = get_content_type(normalized);
	response.set_header("Content-Type", content_type);
	
	// Set Content-Length
	std::ostringstream oss;
	oss << file_size;
	response.set_header("Content-Length", oss.str());
	
	// Serve based on size
	if (file_size < 65536) {
		// Small file: buffer entirely
		serve_small_file(normalized, response);
	} else {
		// Large file: stream via connection
		serve_large_file(normalized, file_size, response, connection);
	}
	
	return true;
}

std::string StaticFileHandler::normalize_path(const std::string& path) const {
	// Normalize path by resolving . and .. components
	// Handles both absolute (/foo/bar) and relative (foo/bar) paths
	
	bool is_absolute = !path.empty() && path[0] == '/';
	std::vector<std::string> components;
	std::string current;
	
	for (size_t i = 0; i < path.size(); ++i) {
		if (path[i] == '/') {
			if (!current.empty()) {
				if (current == "..") {
					// Pop previous component (unless at root)
					if (!components.empty()) {
						components.pop_back();
					}
				} else if (current != ".") {
					// Skip "." (current directory)
					components.push_back(current);
				}
				current.clear();
			}
		} else {
			current += path[i];
		}
	}
	
	// Handle last component
	if (!current.empty()) {
		if (current == "..") {
			if (!components.empty()) {
				components.pop_back();
			}
		} else if (current != ".") {
			components.push_back(current);
		}
	}
	
	// Rebuild path
	std::string normalized;
	if (is_absolute) {
		normalized = "/";
	}
	
	for (size_t i = 0; i < components.size(); ++i) {
		if (i > 0 || is_absolute) {
			normalized += "/";
		}
		normalized += components[i];
	}
	
	// Return at least "/" for absolute paths or empty for relative
	if (normalized.empty() && is_absolute) {
		normalized = "/";
	}
	
	return normalized;
}

bool StaticFileHandler::is_safe_path(const std::string& normalized,
                                     const std::string& root) const {
	// Verify normalized path is within root directory
	// This prevents directory traversal attacks
	
	// Additional check: no null bytes
	if (normalized.find('\0') != std::string::npos) {
		return false;
	}
	
	// Normalize root as well
	std::string normalized_root = normalize_path(root);
	
	// Check prefix - must start with normalized_root
	if (normalized.find(normalized_root) != 0) {
		return false;
	}
	
	// Ensure path is actually within root, not just sharing prefix
	// e.g., /var/www should not match /var/wwwevil/file.txt
	// Valid: normalized == root, or normalized[root.size()] == '/'
	if (normalized.size() > normalized_root.size()) {
		char next_char = normalized[normalized_root.size()];
		// After root, must be / (subpath) or nothing (exact match handled above)
		if (next_char != '/') {
			return false;
		}
	}
	
	return true;
}

bool StaticFileHandler::file_exists(const std::string& path) const {
	// Use access() with F_OK to check file existence (not readability)
	return access(path.c_str(), F_OK) == 0;
}

bool StaticFileHandler::is_readable(const std::string& path) const {
	// Use access() to check file readability
	return access(path.c_str(), R_OK) == 0;
}

bool StaticFileHandler::is_directory(const std::string& path) const {
	struct stat st;
	if (stat(path.c_str(), &st) != 0) {
		return false;
	}
	return S_ISDIR(st.st_mode);
}

size_t StaticFileHandler::get_file_size(const std::string& path) const {
	struct stat st;
	if (stat(path.c_str(), &st) != 0) {
		return 0;
	}
	return static_cast<size_t>(st.st_size);
}

std::string StaticFileHandler::get_content_type(const std::string& path) const {
	// Extract extension and map to MIME type
	size_t dot_pos = path.find_last_of('.');
	if (dot_pos == std::string::npos) {
		return "application/octet-stream";
	}
	
	std::string ext = path.substr(dot_pos);
	
	// Convert to lowercase for case-insensitive comparison
	std::string ext_lower = ext;
	for (size_t i = 0; i < ext_lower.size(); ++i) {
		if (ext_lower[i] >= 'A' && ext_lower[i] <= 'Z') {
			ext_lower[i] = static_cast<char>(ext_lower[i] + ('a' - 'A'));
		}
	}
	
	// MIME type map (from Plan Step 4)
	if (ext_lower == ".html" || ext_lower == ".htm") return "text/html";
	if (ext_lower == ".css") return "text/css";
	if (ext_lower == ".js") return "application/javascript";
	if (ext_lower == ".json") return "application/json";
	if (ext_lower == ".png") return "image/png";
	if (ext_lower == ".jpg" || ext_lower == ".jpeg") return "image/jpeg";
	if (ext_lower == ".gif") return "image/gif";
	if (ext_lower == ".svg") return "image/svg+xml";
	if (ext_lower == ".txt") return "text/plain";
	if (ext_lower == ".pdf") return "application/pdf";
	if (ext_lower == ".xml") return "application/xml";
	if (ext_lower == ".zip") return "application/zip";
	if (ext_lower == ".mp4") return "video/mp4";
	if (ext_lower == ".mp3") return "audio/mpeg";
	
	return "application/octet-stream";
}

void StaticFileHandler::serve_small_file(const std::string& path,
                                         http::Response& response) const {
	// Read entire file into response body
	int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		if (errno == EACCES || errno == EPERM) {
			response = http::Response::error(403, "Forbidden: Permission denied");
		} else if (errno == ENOENT) {
			response = http::Response::error(404, "Not Found");
		} else {
			response = http::Response::error(500, "Internal Server Error: Cannot open file");
		}
		return;
	}
	
	// Get file size
	size_t file_size = get_file_size(path);
	
	// Read entire file
	std::string body;
	body.resize(file_size);
	
	size_t total_read = 0;
	while (total_read < file_size) {
		ssize_t n = read(fd, &body[total_read], file_size - total_read);
		if (n < 0) {
			close(fd);
			response = http::Response::error(500, "Internal Server Error: Read failed");
			return;
		}
		if (n == 0) {
			break; // EOF
		}
		total_read += static_cast<size_t>(n);
	}
	
	close(fd);
	
	// Set response
	response.set_status(200);
	response.set_body(body);
}

void StaticFileHandler::serve_large_file(const std::string& path,
                                         size_t file_size,
                                         http::Response& response,
                                         server::Connection& connection) const {
	// Open file for streaming
	int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		if (errno == EACCES || errno == EPERM) {
			response = http::Response::error(403, "Forbidden: Permission denied");
		} else if (errno == ENOENT) {
			response = http::Response::error(404, "Not Found");
		} else {
			response = http::Response::error(500, "Internal Server Error: Cannot open file");
		}
		return;
	}
	
	// Set response status (headers only, no body)
	response.set_status(200);
	// Content-Type and Content-Length already set by process()
	
	// Setup connection for file streaming
	// Connection will read chunks and send via handle_write_response()
	connection.setup_file_streaming(fd, file_size);
}

void StaticFileHandler::serve_directory_listing(const std::string& dir_path,
                                                const std::string& request_path,
                                                http::Response& response) const {
	// Open directory (Step 22)
	DIR* dir = opendir(dir_path.c_str());
	if (!dir) {
		response = http::Response::error(403, "Forbidden: Cannot read directory");
		return;
	}
	
	std::vector<DirEntry> entries;
	
	// Read all entries
	struct dirent* entry;
	while ((entry = readdir(dir)) != NULL) {
		std::string name = entry->d_name;
		
		// Skip . (current directory)
		if (name == ".") {
			continue;
		}
		
		// Build full path for stat
		std::string full_path = dir_path;
		if (full_path[full_path.size() - 1] != '/') {
			full_path += '/';
		}
		full_path += name;
		
		// Check if directory
		bool is_dir = is_directory(full_path);
		
		entries.push_back(DirEntry(name, is_dir));
	}
	
	closedir(dir);
	
	// Sort: directories first, then alphabetically (Step 22)
	// Using C++98 std::sort with custom comparator
	for (size_t i = 0; i < entries.size(); ++i) {
		for (size_t j = i + 1; j < entries.size(); ++j) {
			bool swap = false;
			
			// Directories before files
			if (entries[i].is_dir != entries[j].is_dir) {
				swap = !entries[i].is_dir && entries[j].is_dir;
			} else {
				// Alphabetical within same type
				swap = entries[i].name > entries[j].name;
			}
			
			if (swap) {
				DirEntry temp = entries[i];
				entries[i] = entries[j];
				entries[j] = temp;
			}
		}
	}
	
	// Generate HTML
	std::ostringstream html;
	html << "<!DOCTYPE html>\n"
	     << "<html>\n"
	     << "<head>\n"
	     << "<meta charset=\"utf-8\">\n"
	     << "<title>Index of " << request_path << "</title>\n"
	     << "<style>\n"
	     << "body { font-family: monospace; margin: 40px; }\n"
	     << "h1 { border-bottom: 1px solid #ccc; }\n"
	     << "ul { list-style: none; padding: 0; }\n"
	     << "li { padding: 5px 0; }\n"
	     << "a { text-decoration: none; color: #0366d6; }\n"
	     << "a:hover { text-decoration: underline; }\n"
	     << ".dir::before { content: '📁 '; }\n"
	     << ".file::before { content: '📄 '; }\n"
	     << "</style>\n"
	     << "</head>\n"
	     << "<body>\n"
	     << "<h1>Index of " << request_path << "</h1>\n"
	     << "<ul>\n";
	
	// Add parent directory link if not root
	if (request_path != "/") {
		html << "<li class=\"dir\"><a href=\"../\">Parent Directory</a></li>\n";
	}
	
	// Add entries
	for (size_t i = 0; i < entries.size(); ++i) {
		const DirEntry& e = entries[i];
		
		// Skip .. (we handle parent directory above)
		if (e.name == "..") {
			continue;
		}
		
		std::string href = e.name;
		if (e.is_dir) {
			href += "/";
		}
		
		std::string css_class = e.is_dir ? "dir" : "file";
		
		html << "<li class=\"" << css_class << "\">"
		     << "<a href=\"" << href << "\">" << e.name;
		
		if (e.is_dir) {
			html << "/";
		}
		
		html << "</a></li>\n";
	}
	
	html << "</ul>\n"
	     << "</body>\n"
	     << "</html>\n";
	
	// Set response
	response.set_status(200);
	response.set_header("Content-Type", "text/html; charset=utf-8");
	response.set_body(html.str());
}

} // namespace handler
