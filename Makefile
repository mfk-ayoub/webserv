# Example Makefile

# Build directories
SRCSDIR := src
INCDIR := include
BUILDDIR := build
OBJSDIR := $(BUILDDIR)

# Relative include files
INCLUDES := -I$(INCDIR)

# Toolchain and flags
CXX := c++
CXXFLAGS := -Wall\
			-Werror\
			-Wextra\
			-Wconversion\
			-Wsign-conversion\
			-Wdouble-promotion\
			-Wold-style-cast\
			-Wnon-virtual-dtor\
			-Wmissing-declarations\
			-Wmissing-include-dirs\
			-O3\
			-std=c++98\
			$(INCLUDES)\
			-MMD\
			-MP\
			-MF

# Mandatory files
SRCS := $(shell find $(SRCSDIR) -name '*.cpp')
OBJS := $(SRCS:$(SRCSDIR)/%.cpp=$(OBJSDIR)/%.o)
OBJS_DEPS := $(OBJS:%.o=%.d.mk)

# Main target
NAME := webserv
TARGET := $(BUILDDIR)/$(NAME)

# Default target
.DEFAULT_GOAL := $(TARGET)

# Build main target
$(TARGET): $(OBJS)
	$(CXX) $^ -o $@

# Build object files dependencies
-include $(OBJS_DEPS)

# Compile source files to object files
$(OBJSDIR)/%.o: $(SRCSDIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(OBJSDIR)/$*.d.mk -c $< -o $@


# Intermediate files
.SECONDARY: $(OBJS) $(OBJS_DEPS)

# Phony targets
.PHONY: all clean fclean re

# Build all targets
all: $(TARGET)

# Clean object files
clean:
	rm -rf $(OBJS) $(OBJS_DEPS)

# Clean all
fclean: clean
	rm -rf $(BUILDDIR)

# Clean slate rebuild
re: fclean all

# --- Test infrastructure ---

# Test directories and files
TESTDIR := test
TESTBUILD := $(BUILDDIR)/test

TEST_SRCS := $(shell find $(TESTDIR) -name 'test_*.cpp')
# Exclude test_integration from regular test run (requires live server)
TEST_SRCS := $(filter-out $(TESTDIR)/test_integration.cpp, $(TEST_SRCS))
TEST_OBJS := $(TEST_SRCS:$(TESTDIR)/%.cpp=$(TESTBUILD)/%.o)
TEST_BINS := $(TEST_SRCS:$(TESTDIR)/%.cpp=$(TESTBUILD)/%)
TEST_DEPS := $(TEST_OBJS:%.o=%.d.mk)

# Filter out main.o from project objects to prevent multiple main() definitions
OBJS_NO_MAIN := $(filter-out $(OBJSDIR)/main.o, $(OBJS))

# Include test dependencies
-include $(TEST_DEPS)

# Compile test source to object files
# Note: Uses strict $(CXXFLAGS) logic to generate dependencies matching main build
$(TESTBUILD)/%.o: $(TESTDIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(TESTBUILD)/$*.d.mk -c $< -o $@

# Link test binaries
$(TESTBUILD)/%: $(TESTBUILD)/%.o $(OBJS_NO_MAIN)
	$(CXX) $^ -o $@

# Run all tests
test: $(TARGET) $(TEST_BINS)
	@for t in $(TEST_BINS); do \
		echo "→ Running $$t"; \
		$$t || exit 1; \
	done

# Update Phony targets and Secondary files
.SECONDARY: $(TEST_OBJS) $(TEST_DEPS) $(TEST_BINS)
.PHONY: all clean fclean re test
