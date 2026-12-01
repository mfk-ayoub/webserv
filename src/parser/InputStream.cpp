#include "parser/InputStream.hpp"

namespace parser {

InputStream::InputStream(const char* data, size_t size)
	: data_(data), size_(size), position_(0) {}

size_t InputStream::position() const {
	return position_;
}

bool InputStream::eof() const {
	return position_ >= size_;
}

size_t InputStream::pin() const {
	return position_;
}

void InputStream::reset(size_t checkpoint) {
	position_ = checkpoint;
}

char InputStream::peek(size_t offset) const {
	size_t index = position_ + offset;
	if (index >= size_) {
		return '\0';
	}
	return data_[index];
}

void InputStream::consume(size_t count) {
	position_ += count;
	if (position_ > size_) {
		position_ = size_;
	}
}

const char* InputStream::current() const {
	if (position_ >= size_) {
		return data_ + size_;
	}
	return data_ + position_;
}

size_t InputStream::remaining() const {
	if (position_ >= size_) {
		return 0;
	}
	return size_ - position_;
}

} // namespace parser
