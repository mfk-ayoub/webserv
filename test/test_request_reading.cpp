#include "server/Connection.hpp"
#include "server/ConnectionPool.hpp"
#include "server/TimeSource.hpp"
#include "server/EventSource.hpp"
#include <iostream>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <fcntl.h>

// Test simple GET request
static void test_simple_get() {
std::cout << "test_simple_get... ";

server::TimeSource time_source;
server::Connection::TimeoutConfig timeout_config;
server::ConnectionPool pool(10, &time_source, NULL, timeout_config);

int socks[2];
assert(socketpair(AF_UNIX, SOCK_STREAM, 0, socks) == 0);

// Set non-blocking mode (required for edge-triggered recv loop)
int flags = fcntl(socks[0], F_GETFL, 0);
assert(fcntl(socks[0], F_SETFL, flags | O_NONBLOCK) == 0);
flags = fcntl(socks[1], F_GETFL, 0);
assert(fcntl(socks[1], F_SETFL, flags | O_NONBLOCK) == 0);

struct sockaddr_storage peer_addr = {};
server::Connection* conn = pool.acquire(socks[0], peer_addr, NULL);
assert(conn != NULL);

// Send complete request
const char* request =
"GET /test HTTP/1.0\r\n"
"Host: localhost\r\n"
"\r\n";

ssize_t sent = send(socks[1], request, std::strlen(request), 0);
assert(sent > 0);

// Simulate EPOLLIN - pass the socket fd that would be returned by epoll
conn->handle_event(socks[0], EPOLLIN);

// Should complete
assert(conn->state() == server::CONN_PROCESSING || 
       conn->state() == server::CONN_WRITING_RESPONSE);

assert(conn->request().method == http::GET);
assert(conn->request().path.to_string() == "/test");

close(socks[0]);
close(socks[1]);
pool.release(conn);

std::cout << "PASS" << std::endl;
}

// Test incremental (split packet) request
static void test_incremental() {
std::cout << "test_incremental... ";

server::TimeSource time_source;
server::Connection::TimeoutConfig timeout_config;
server::ConnectionPool pool(10, &time_source, NULL, timeout_config);

int socks[2];
assert(socketpair(AF_UNIX, SOCK_STREAM, 0, socks) == 0);

// Set non-blocking mode (required for edge-triggered recv loop)
int flags = fcntl(socks[0], F_GETFL, 0);
assert(fcntl(socks[0], F_SETFL, flags | O_NONBLOCK) == 0);
flags = fcntl(socks[1], F_GETFL, 0);
assert(fcntl(socks[1], F_SETFL, flags | O_NONBLOCK) == 0);

struct sockaddr_storage peer_addr = {};
server::Connection* conn = pool.acquire(socks[0], peer_addr, NULL);

// Chunk 1
const char* chunk1 = "GET /split HTTP/1.0\r\n";
send(socks[1], chunk1, std::strlen(chunk1), 0);
conn->handle_event(socks[0], EPOLLIN);
assert(conn->state() == server::CONN_READING_REQUEST);

// Chunk 2
const char* chunk2 = "Host: localhost\r\n\r\n";
send(socks[1], chunk2, std::strlen(chunk2), 0);
conn->handle_event(socks[0], EPOLLIN);

assert(conn->state() == server::CONN_PROCESSING || 
       conn->state() == server::CONN_WRITING_RESPONSE);
assert(conn->request().path.to_string() == "/split");

close(socks[0]);
close(socks[1]);
pool.release(conn);

std::cout << "PASS" << std::endl;
}

// Test large body streaming (>16KB) with Protected Header Zone
static void test_large_body() {
std::cout << "test_large_body... ";

server::TimeSource time_source;
server::Connection::TimeoutConfig timeout_config;
server::ConnectionPool pool(10, &time_source, NULL, timeout_config);

int socks[2];
assert(socketpair(AF_UNIX, SOCK_STREAM, 0, socks) == 0);

// Set non-blocking mode (required for edge-triggered recv loop)
int flags = fcntl(socks[0], F_GETFL, 0);
assert(fcntl(socks[0], F_SETFL, flags | O_NONBLOCK) == 0);
flags = fcntl(socks[1], F_GETFL, 0);
assert(fcntl(socks[1], F_SETFL, flags | O_NONBLOCK) == 0);

struct sockaddr_storage peer_addr = {};
server::Connection* conn = pool.acquire(socks[0], peer_addr, NULL);

// 20KB body
const size_t body_size = 20480;
char headers[256];
int hlen = std::sprintf(headers,
"POST /upload HTTP/1.0\r\n"
"Content-Length: %zu\r\n"
"\r\n", body_size);

send(socks[1], headers, static_cast<size_t>(hlen), 0);

// Send body in 2KB chunks
char chunk[2048];
std::memset(chunk, 'A', sizeof(chunk));
for (size_t sent = 0; sent < body_size; sent += sizeof(chunk)) {
size_t csize = (sent + sizeof(chunk) > body_size) ? (body_size - sent) : sizeof(chunk);
send(socks[1], chunk, csize, 0);
}

// Unix domain sockets buffer data - give time for all to queue
usleep(50000);  // 50ms

// Process all data - recv loop will read chunks until EAGAIN
conn->handle_event(socks[0], EPOLLIN);

// Should complete with full body
assert(conn->state() == server::CONN_PROCESSING || 
       conn->state() == server::CONN_WRITING_RESPONSE);
assert(conn->request().body.size() == body_size);

close(socks[0]);
close(socks[1]);
pool.release(conn);

std::cout << "PASS" << std::endl;
}

int main() {
std::cout << "Running Request Reading Handler tests...\n\n";

test_simple_get();
test_incremental();
test_large_body();

std::cout << "\nAll Request Reading Handler tests passed!\n";
return 0;
}
