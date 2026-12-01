#ifndef PARSER_STRINGVIEW_HPP
#define PARSER_STRINGVIEW_HPP

#include <string>
#include <cstddef>

namespace parser {

/**
 * Zero-copy string view referencing external buffer.
 * Does not own the underlying data.
 */
class StringView {
public:
	StringView();
	StringView(const char* data, size_t size);
	
	const char* data() const;
	size_t size() const;
	bool empty() const;
	
	char operator[](size_t index) const;
	std::string to_string() const;
	
	// Comparison operators
	bool operator==(const StringView& other) const;
	bool operator!=(const StringView& other) const;
	bool operator==(const char* str) const;
	bool operator!=(const char* str) const;
	
	// Output operator for logging/debugging
	friend std::ostream& operator<<(std::ostream& os, const StringView& view);

private:
	const char* data_;
	size_t size_;
};

} // namespace parser

#endif // PARSER_STRINGVIEW_HPP
