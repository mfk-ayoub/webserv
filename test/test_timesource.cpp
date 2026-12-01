#include "server/TimeSource.hpp"
#include <iostream>
#include <unistd.h>

using namespace server;

int main() {
	std::cout << "Testing TimeSource..." << std::endl;
	
	TimeSource clock;
	
	time_t t1 = clock.now();
	std::cout << "Initial time: " << t1 << std::endl;
	
	sleep(2);
	clock.update();
	
	time_t t2 = clock.now();
	std::cout << "After 2s: " << t2 << std::endl;
	std::cout << "Elapsed: " << clock.elapsed(t1) << "s" << std::endl;
	
	if (clock.elapsed(t1) >= 2) {
		std::cout << "✓ TimeSource working correctly" << std::endl;
		return 0;
	} else {
		std::cout << "✗ TimeSource not accurate" << std::endl;
		return 1;
	}
}
