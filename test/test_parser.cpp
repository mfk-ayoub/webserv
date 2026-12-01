#include "parser/InputStream.hpp"
#include "parser/Lexer.hpp"
#include "parser/CharClass.hpp"
#include <iostream>
#include <cassert>

using namespace parser;

// Helper predicates for testing
struct is_space_pred {
const CharClass& cc;
is_space_pred(const CharClass& c) : cc(c) {}
bool operator()(char c) const { return cc.is_space(c); }
};

static void test_string_view() {
const char* data = "Hello, World!";
StringView view(data, 13);

assert(view.size() == 13);
assert(!view.empty());
assert(view[0] == 'H');
assert(view == "Hello, World!");
assert(view.to_string() == "Hello, World!");

// Test NULL safety
StringView empty;
assert(empty.to_string() == "");

	std::cout << "✓ StringView tests passed" << std::endl;
}

static void test_input_stream() {
const char* data = "abcdef";
InputStream stream(data, 6);

assert(stream.peek() == 'a');
assert(stream.position() == 0);

stream.consume(2);
assert(stream.peek() == 'c');
assert(stream.position() == 2);

size_t checkpoint = stream.pin();
stream.consume(2);
assert(stream.peek() == 'e');

stream.reset(checkpoint);
assert(stream.peek() == 'c');
assert(stream.position() == 2);

	std::cout << "✓ InputStream tests passed" << std::endl;
}

static void test_char_class() {
// Instance-based CharClass (prevents HTTP/TOML parser collision)
CharClass cc;

assert(cc.is_digit('5'));
assert(!cc.is_digit('a'));

assert(cc.is_alpha('z'));
assert(cc.is_alpha('Z'));
assert(!cc.is_alpha('5'));

assert(cc.is_hex('a'));
assert(cc.is_hex('F'));
assert(cc.is_hex('9'));
assert(!cc.is_hex('g'));

assert(cc.is_space(' '));
assert(cc.is_space('\t'));
assert(!cc.is_space('a'));

	std::cout << "✓ CharClass tests passed" << std::endl;
}

static void test_lexer() {
const char* data = "GET /path HTTP/1.0\r\n";
InputStream stream(data, 20);
Lexer lexer(stream);

// Test resolve_string
assert(lexer.resolve_string("GET"));
assert(lexer.resolve_char(' '));

// Test consume_until
StringView path = lexer.consume_until(' ');
assert(path == "/path");

lexer.resolve_char(' ');

StringView version = lexer.consume_until('\r');
assert(version == "HTTP/1.0");

std::cout << "✓ Lexer basic tests passed" << std::endl;

// Test commit() logic
const char* data2 = "  token  ";
InputStream stream2(data2, 9);
Lexer lexer2(stream2);
CharClass cc;

// Consume spaces using predicate functor
is_space_pred pred(cc);
lexer2.consume_while(pred);

// Commit should return the spaces
StringView spaces = lexer2.commit();
assert(spaces.size() == 2);
assert(spaces == "  ");

// Consume word
lexer2.consume_until(' ');
StringView word = lexer2.commit();
assert(word == "token");

std::cout << "✓ Lexer commit() tests passed" << std::endl;
}

int main() {
std::cout << "Running parser primitive tests..." << std::endl;

test_string_view();
test_input_stream();
test_char_class();
test_lexer();

std::cout << "\n✓ All tests passed!" << std::endl;
return 0;
}
