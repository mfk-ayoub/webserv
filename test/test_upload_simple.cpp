#include "handler/UploadHandler.hpp"
#include "http/Request.hpp"
#include "http/Response.hpp"
#include "config/Config.hpp"
#include "server/Connection.hpp"
#include <iostream>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

int main() {
	int ret = system("rm -rf /tmp/test_uploads && mkdir -p /tmp/test_uploads");
	(void)ret;
	
	handler::UploadHandler handler;
	http::Request request;
	http::Response response;
	config::RouteConfig route;
	server::Connection conn;
	
	route.upload_dir = "/tmp/test_uploads";
	route.max_body_size = 1024 * 1024;
	
	request.method = http::POST;
	request.path = parser::StringView("/upload/test.txt", 16);
	request.headers["content-length"] = "12";
	request.body = "Hello World!";
	
	std::cout << "Calling handler.process()..." << std::endl;
	bool result = handler.process(request, route, response, conn);
	
	std::cout << "Result: " << (result ? "true" : "false") << std::endl;
	std::cout << "Status: " << response.status_code() << std::endl;
	std::cout << "Body: " << response.body().substr(0, 200) << std::endl;
	
	ret = system("ls -la /tmp/test_uploads/");
	(void)ret;
	
	struct stat st;
	if (stat("/tmp/test_uploads/test.txt", &st) == 0) {
		std::cout << "\n✓ File exists! Size: " << st.st_size << " bytes" << std::endl;
		ret = system("cat /tmp/test_uploads/test.txt");
		(void)ret;
		std::cout << std::endl;
		return 0;
	} else {
		std::cout << "\n✗ File NOT created!" << std::endl;
		return 1;
	}
}
