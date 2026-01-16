# ═══════════════════════════════════════════════════════════════════════════════
# HABER-GENIUS 7.0 Makefile
# ═══════════════════════════════════════════════════════════════════════════════

CXX = g++
CXXFLAGS = -std=c++17 -O3 -Wall -Wextra -fopenmp -pthread
DEBUG_FLAGS = -g -DDEBUG -fsanitize=address
INCLUDES = -I.

# Targets
TARGET = haber_genius_7
SRC = src/haber_main.cpp

.PHONY: all clean debug run test

all: $(TARGET)

$(TARGET): $(SRC)
	@echo "═══════════════════════════════════════════════════════════════════"
	@echo "Building HABER-GENIUS 7.0..."
	@echo "═══════════════════════════════════════════════════════════════════"
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< -o $@
	@echo "Build complete: $(TARGET)"

debug: $(SRC)
	@echo "Building debug version..."
	$(CXX) $(CXXFLAGS) $(DEBUG_FLAGS) $(INCLUDES) $< -o $(TARGET)_debug

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET) $(TARGET)_debug
	rm -f *.log *.csv *.bin
	rm -f haber_output_*

# Documentation
docs:
	@echo "Generating documentation..."
	@mkdir -p docs/html
	@echo "Documentation would be generated here (doxygen required)"

# Line count
stats:
	@echo "═══════════════════════════════════════════════════════════════════"
	@echo "Code Statistics:"
	@echo "═══════════════════════════════════════════════════════════════════"
	@wc -l include/*.hpp src/*.cpp
	@echo "═══════════════════════════════════════════════════════════════════"
