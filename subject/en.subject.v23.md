# Webserv

## Summary
This project is about writing a single threaded concurent non-blocking epoll based C++98 web server implementation using an uniform parser for for both parsing a TOML subset based configuration for the server and lazy parsing HTTP specification (initially 1.0) to conform to the concurent non-blocking nature of the server, file upload capability, and CGI specification compliance.


## General rules
- Program must not crash under any circumstances (even if it runs out of memory) or terminate unexpectedly.
- If this occurs, the project will be considered non-functional.
- The project must provide a Makefile that compiles the source files. It must not perform
unnecessary relinking.
- The Makefile must at *least* contain the rules `$(NAME)`, `all`, `clean`, `fclean` and `re`.
- The code must compile with `c++` and the flags `-Wall` `-Wextra` `-Werror`, but must be tested for both `clang++` and `g++`.
- The code must comply with the C++98 standard and should still compile when adding the flag `-std=c++98`.
- The codebase should leverage as many C++ features as possible instead of C (e.g. <cstring> over <string.h>, etc). It's allowed to use C functions, but it's prefered to use their C++ counterparts if possible.
- Any external library and Boost libraries are forbidden.


## Mandatory part
- **Program name**: webserv.  Executable should be executed as ./webserv <configuration_file>
- **Turn in files**: Makefile, *.{h, hpp}, *.cpp, *.tpp, *.ipp, configuration files.
- **Makefile**: at least NAME, all, clean, fclean, re.
- **Arguments**: A configuration file.
- **Allowed external (System) functions**: All functionality must be implemented in C++ 98.
`execve`, `pipe`, `strerror`, `gai_strerror`, `errno`, `dup`, `dup2`, `fork`, `socketpair`, `htons`, `htonl`, `ntohs`, `ntohl`, `select`, `poll`, `epoll` (`epoll_create`, `epoll_ctl`, `epoll_wait`), `kqueue` (`kqueue`, `kevent`), `socket`, `accept`, `listen`, `send`, `recv`, `chdir`, `bind`, `connect`, `getaddrinfo`, `freeaddrinfo`, `setsockopt`, `getsockname`, `getprotobyname`, `fcntl`, `close`, `read`, `write`, `waitpid`, `kill`, `signal`, `access`, `stat`, `open`, `unlink`, `opendir`, `readdir` and `closedir`.

> **Note**: Even though `poll`, `selec`, and `kqueue` are mentioned in the subject specification, the equivalent function `epoll` is what is prefered.

> **Warning**: Please refer to the RFCs defining the HTTP protocol, Although it's not required to implement the entire RFCs, refering to it will help develop the required features. The HTTP 1.0 is suggested as a reference point, but not enforced.

### Requirements
- The program must use a configuration file, provided as an argument on the command line, or available in a default path or list of possible valid paths.
- The project cannot `execve` another web server.
- The server must remain non-blocking at all times and properly handle client disconnections when necessary.
- It must be non-blocking and use only 1 `epoll` for all the I/O operations between the clients and the server listen included.
- `epoll` must monitor both reading and writing simultaneously.
- It must never do a read or a write operation without going through `epoll`.
- Checking the value of `errno` to adjust the server behaviour is strictly forbidden after performing a read or write operation.
- It's not required to use `epoll` for regular disk files. `read` and `write` on them do not require readiness notifications.

> **Warning**: I/O that can wait for data (sockets, pipes/FIFOs, etc.) must be  non-blocking and driven by a single `epoll`. Calling `read`/`recv` or `write`/`send` on these descriptors without prior readiness will render the project non-functional. Regular disk files are exempt.

- When using `epoll`, use of associated macro or helper function is permitted.
- A request to the server should never hang indefinitely.
- The server must be compatible with standard web browsers.
- NGINX may be used to compare headers and answer behaviours with correct HTTP version compatibility.
- HTTP response status codes must be accurate.
- The server must have default error pages if none are provided.
- Use of `fork` for anything other than CGI is forbidden (e.g. PHP, Python, etc).
- The server must be able to serve a fully static website.
- Clients must be able to upload files.
- The server must support CGI.
- At least `GET`, `POST`, and `DELETE` HTTP methods might be suported.
- Stress testing the server is mandatory to ensure it remains available at all times.
- The server must be able to listen to multiple ports to deliver different content.

> **Warning**: It's deliberately chosen that the initial specification support only a subset of the HTTP RFC. And in this context, the virtual host feature is considered out of scope.


### Configuration file

> **Tip**: Inspiration can be taken from the ’server’ section of the NGINX configuration file.

In the configuration file, there should be capability to:
- Define all the interface:port pairs on which the server will listen to.
- Set up default error pages.
- Set the maximum allowed size for client request bodies.
- Specify rules or configurations on a URL/route (No regex required) among the following:
  - List of accepted HTTP methods for the route.
  - HTTP redirection.
  - Directory where the requested file should be located (e.g. if `URL/kapouet` is rooted to `/tmp/www`, `URL/kapouet/pouic/toto/pouet` will search for` /tmp/www/pouic/toto/pouet`).
  - Enabling or disabling directory listing.
  - Default file to serve when the requested resource is a directory.
  - Uploading files from the clients to the server is authorized, and storage location is provided.
  - Execution of CGI, based on file extension (for example .php). Here are some specific remarks regarding that:
    - Support environment variables involved in the web server-CGI communication. The full request and arguments provided by the client must be available to the CGI.
    - If chunked request is supported by the HTTP version, server needs to unchunk them, the CGI will expect EOF as the end of the body.
    - The same applies to the output of the CGI. If no content_length is returned from the CGI, EOF will mark the end of the returned data.
    - The CGI should be run in the correct directory for relative path file access.
    - The server should support at least one CGI (php-CGI, Python, etc).

A configuration and default files must be provideds to test and demonstrate that every feature works during assessement. Supporting other rules or configuration information in the file is allowed in the limit of the specification scope.

> **Note**: Any question about a specific behaviour, can be compared against NGINX’s.

> **Warning**: Resilience is key. Your server must remain operational at all times.

> **Warning**: Different tests must be conducted in a more suitable language, such as PHP, Python or Golang, among others, even in C or C++ in regard to CGI.


## Bonus part

Here are some additional features that can implemented in this iteration:
- Support of cookies and session management with provision of simple examples to demonstrate that.
- Handling of multiple CGIs.

> **Warning**: The bonus part will only be assessed if the mandatory part is fully completed without issues. If there is a failure to meet all the mandatory requirements, bonus part will not be concidered functional.
