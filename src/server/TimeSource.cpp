#include "server/TimeSource.hpp"
#include <fstream>

namespace server {

TimeSource::TimeSource() : cached_time_(0) {
	update();
}

time_t TimeSource::parse_uptime() {
	std::ifstream ifs("/proc/uptime");
	if (!ifs) {
		return cached_time_; // Fallback to last known value
	}
	
	double uptime_seconds;
	ifs >> uptime_seconds; // C++98 stream extraction
	
	if (ifs.fail()) {
		return cached_time_;
	}
	
	return static_cast<time_t>(uptime_seconds);
}

void TimeSource::update() {
	cached_time_ = parse_uptime();
}

time_t TimeSource::now() const {
	return cached_time_;
}

time_t TimeSource::elapsed(time_t start) const {
	return cached_time_ - start;
}

} // namespace server
