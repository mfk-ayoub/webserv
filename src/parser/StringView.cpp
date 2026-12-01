#include "parser/StringView.hpp"
#include <cstring>
#include <iostream>

namespace parser {

StringView::StringView() : data_(NULL), size_(0) {}

StringView::StringView(const char* data, size_t size)
	: data_(data), size_(size) {}

const char* StringView::data() const {
	return data_;
}

size_t StringView::size() const {
	return size_;
}

bool StringView::empty() const {
	return size_ == 0;
}

char StringView::operator[](size_t index) const {
	return data_[index];
}

std::string StringView::to_string() const {
	if (data_ == NULL || size_ == 0) {
		return std::string();
	}
	return std::string(data_, size_);
}

bool StringView::operator==(const StringView& other) const {
	if (size_ != other.size_) {
		return false;
	}
	return std::memcmp(data_, other.data_, size_) == 0;
}

bool StringView::operator!=(const StringView& other) const {
	return !(*this == other);
}

bool StringView::operator==(const char* str) const {
	size_t len = std::strlen(str);
	if (size_ != len) {
		return false;
	}
	return std::memcmp(data_, str, size_) == 0;
}

bool StringView::operator!=(const char* str) const {
	return !(*this == str);
}

std::ostream& operator<<(std::ostream& os, const StringView& view) {
	if (view.data_ != NULL && view.size_ > 0) {
		os.write(view.data_, static_cast<std::streamsize>(view.size_));
	}
	return os;
}

} // namespace parser
