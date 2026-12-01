#include "handler/UploadHandler.hpp"
#include "server/Connection.hpp"
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <sstream>

namespace handler {

UploadHandler::UploadHandler() {
}

UploadHandler::~UploadHandler() {
}

bool UploadHandler::process(const http::Request& request,
                            const config::RouteConfig& route,
                            http::Response& response,
                            server::Connection& connection) {
	(void)connection; // Not needed for uploads (body already in request)
	
	// 1. Verify POST method
	if (request.method != http::POST) {
		response = http::Response::error(405, "Method Not Allowed: Upload requires POST");
		response.set_header("Allow", "POST");
		return false;
	}
	
	// 2. Check Content-Length presence (HTTP/1.0 requirement)
	if (!request.has_header("Content-Length") && !request.body.empty()) {
		// Body present but no Content-Length - protocol violation
		response = http::Response::error(411, "Length Required");
		return false;
	}
	
	// 3. Validate body size against route max_body_size
	if (request.body.size() > route.max_body_size) {
		response = http::Response::error(413, "Payload Too Large");
		return false;
	}
	
	// 4. Check Content-Type for multipart
	// Raw upload handler stores body directly - cannot parse multipart
	// For multipart uploads, configure route with cgi_enabled + CGI script
	std::string content_type = request.get_header("Content-Type");
	
	if (content_type.find("multipart/form-data") != std::string::npos) {
		response = http::Response::error(415, 
			"Unsupported Media Type: Use raw POST body for uploads, or configure CGI for multipart");
		return false;
	}
	
	// 5. Extract or generate filename
	std::string filename = extract_filename(request.path.to_string(), route.path);
	if (filename.empty()) {
		filename = generate_filename();
	}
	
	// 6. Sanitize filename
	filename = sanitize_filename(filename);
	if (filename.empty() || !is_safe_filename(filename)) {
		response = http::Response::error(400, "Bad Request: Invalid filename");
		return false;
	}
	
	// 7. Construct full path
	std::string upload_dir = route.upload_dir;
	if (upload_dir.empty()) {
		response = http::Response::error(500, 
			"Internal Server Error: Upload directory not configured");
		return false;
	}
	
	// Ensure upload_dir ends with /
	if (upload_dir[upload_dir.size() - 1] != '/') {
		upload_dir += '/';
	}
	
	std::string full_path = upload_dir + filename;
	
	// 8. Write file
	if (!write_upload(full_path, request.body, response)) {
		return false; // Response already set by write_upload
	}
	
	// 9. Generate 201 Created with Location header
	response.set_status(201);
	// If filename was extracted from path (user-provided), use path as-is
	// If filename was generated, append it to path
	std::string request_filename = extract_filename(request.path.to_string(), route.path);
	if (!request_filename.empty()) {
		// User provided filename in path - use path directly
		response.set_header("Location", request.path.to_string());
	} else {
		// Generated filename - append to path
		std::string path_str = request.path.to_string();
		if (!path_str.empty() && path_str[path_str.size() - 1] != '/') {
			path_str += '/';
		}
		response.set_header("Location", path_str + filename);
	}
	
	std::ostringstream body;
	body << "<html><head><title>201 Created</title></head>"
	     << "<body><h1>Upload Successful</h1>"
	     << "<p>File uploaded: <code>" << filename << "</code></p>"
	     << "<p>Size: " << request.body.size() << " bytes</p>"
	     << "</body></html>";
	response.set_body(body.str());
	response.set_header("Content-Type", "text/html");
	
	return true;
}

std::string UploadHandler::extract_filename(const std::string& path, const std::string& route_prefix) const {
	// Extract filename from path after stripping route prefix
	// Example: path="/upload/document.pdf", route_prefix="/upload" → "document.pdf"
	// Example: path="/upload", route_prefix="/upload" → "" (generate filename)
	
	// Strip query string first: /upload/file.txt?foo=bar → /upload/file.txt
	std::string clean_path = path;
	size_t query_pos = clean_path.find('?');
	if (query_pos != std::string::npos) {
		clean_path = clean_path.substr(0, query_pos);
	}
	
	// Strip route prefix to get relative path
	std::string relative_path;
	if (clean_path.size() > route_prefix.size() &&
	    clean_path.substr(0, route_prefix.size()) == route_prefix) {
		relative_path = clean_path.substr(route_prefix.size());
	} else if (clean_path == route_prefix) {
		// Path exactly matches route - no filename provided
		return "";
	} else {
		// Path doesn't start with route prefix - use full path
		relative_path = clean_path;
	}
	
	// Skip leading slash if present
	if (!relative_path.empty() && relative_path[0] == '/') {
		relative_path = relative_path.substr(1);
	}
	
	// Extract last segment (filename) from relative path
	size_t last_slash = relative_path.find_last_of('/');
	std::string filename;
	if (last_slash == std::string::npos) {
		filename = relative_path;
	} else {
		filename = relative_path.substr(last_slash + 1);
	}
	
	return filename;
}

std::string UploadHandler::generate_filename() const {
	// Generate filename using XorShift PRNG seeded from /dev/urandom
	uint32_t seed = 0;
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	if (fd >= 0) {
		ssize_t n = read(fd, &seed, sizeof(seed));
		close(fd);
		if (n != sizeof(seed)) {
			seed = 12345; // Fallback
		}
	} else {
		seed = 12345; // Fallback
	}
	
	// XorShift PRNG (avoid zero state)
	if (seed == 0) seed = 1;
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	uint32_t random = seed;
	
	// Format as upload_<hex>.bin
	std::ostringstream oss;
	oss << "upload_";
	
	// Convert to hex manually (no std::hex in all C++98 implementations)
	char hex[9];
	snprintf(hex, sizeof(hex), "%08x", random);
	oss << hex << ".bin";
	
	return oss.str();
}

std::string UploadHandler::sanitize_filename(const std::string& filename) const {
	// Remove dangerous characters: .., /, \, null bytes
	// Limit to 255 chars
	// Allow: alphanumeric, common punctuation that's safe in filenames
	// Note: Following common filesystem conventions (POSIX + Windows safe)
	
	std::string sanitized;
	sanitized.reserve(filename.size());
	
	for (size_t i = 0; i < filename.size() && sanitized.size() < 255; ++i) {
		char c = filename[i];
		
		// Allow alphanumeric
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		    (c >= '0' && c <= '9')) {
			sanitized += c;
		}
		// Allow safe punctuation: . - _ , ( ) [ ] @ # $ % + = ~
		else if (c == '.' || c == '-' || c == '_' || c == ',' ||
		         c == '(' || c == ')' || c == '[' || c == ']' ||
		         c == '@' || c == '#' || c == '$' || c == '%' ||
		         c == '+' || c == '=' || c == '~') {
			sanitized += c;
		}
		// Convert spaces to underscores (common practice)
		else if (c == ' ') {
			sanitized += '_';
		}
		// Skip dangerous characters (/, \, null, <, >, :, ", |, ?, *)
	}
	
	// Prevent empty or starts with dot (hidden files)
	if (sanitized.empty() || sanitized[0] == '.') {
		return "";
	}
	
	// Prevent multiple dots (..  traversal)
	if (sanitized.find("..") != std::string::npos) {
		return "";
	}
	
	return sanitized;
}

bool UploadHandler::is_safe_filename(const std::string& filename) const {
	// Final safety check after sanitization
	if (filename.empty() || filename.size() > 255) {
		return false;
	}
	
	// No path separators
	if (filename.find('/') != std::string::npos ||
	    filename.find('\\') != std::string::npos) {
		return false;
	}
	
	// No traversal
	if (filename.find("..") != std::string::npos) {
		return false;
	}
	
	// No null bytes
	if (filename.find('\0') != std::string::npos) {
		return false;
	}
	
	return true;
}

bool UploadHandler::write_upload(const std::string& full_path,
                                 const std::string& body,
                                 http::Response& response) const {
	// Open file with O_CREAT | O_EXCL to prevent overwriting
	// Permissions: 0644 (owner read/write, group read, others read)
	int fd = open(full_path.c_str(), 
	              O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC,
	              S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH); // 0644
	
	if (fd < 0) {
		if (errno == EEXIST) {
			response = http::Response::error(409, 
				"Conflict: File already exists");
		} else if (errno == ENOSPC) {
			response = http::Response::error(507, 
				"Insufficient Storage: Disk full");
		} else if (errno == EACCES || errno == EPERM) {
			response = http::Response::error(403, 
				"Forbidden: Permission denied");
		} else {
			response = http::Response::error(500, 
				"Internal Server Error: Cannot create file");
		}
		return false;
	}
	
	// Write body (synchronous - regular file exempt from epoll)
	size_t total_written = 0;
	while (total_written < body.size()) {
		ssize_t n = write(fd, body.data() + total_written, 
		                  body.size() - total_written);
		if (n < 0) {
			close(fd);
			unlink(full_path.c_str()); // Clean up partial file
			
			if (errno == ENOSPC) {
				response = http::Response::error(507, 
					"Insufficient Storage: Disk full during write");
			} else {
				response = http::Response::error(500, 
					"Internal Server Error: Write failed");
			}
			return false;
		}
		total_written += static_cast<size_t>(n);
	}
	
	close(fd);
	return true;
}

} // namespace handler
