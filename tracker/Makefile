# --- Variables ---
# CXX: which compiler to invoke. g++ is the GNU C++ compiler.
CXX := g++

# CXXFLAGS: compiler flags.
#   -std=c++17   -> use the C++17 language standard (as agreed)
#   -Wall        -> enable "all" common warnings (catches bugs early, e.g. unused variables)
#   -Wextra      -> even more warnings beyond -Wall
#   -pthread     -> link against the POSIX threads library (we'll need this soon
#                   for multi-client handling; harmless to add now)
#   -g           -> include debug symbols, so tools like gdb/valgrind can point
#                   to exact line numbers when something crashes or leaks memory
CXXFLAGS := -std=c++17 -Wall -Wextra -pthread -g

# Name of the final executable the assignment expects: "tracker"
TARGET := tracker

# Find all .cpp files inside src/ automatically, so we don't have to
# list every new file by hand as the project grows.
SRC := $(wildcard src/*.cpp)

# Convert each src/foo.cpp -> src/foo.o (object file names)
OBJ := $(SRC:.cpp=.o)

# --- Targets ---

# "all" is the default target: running `make` with no arguments builds this.
# It depends on $(TARGET), so make will build the binary.
all: $(TARGET)

# Rule: to build $(TARGET), we need all the .o files.
# $@ = the target name (i.e. "tracker")
# $^ = all prerequisites (i.e. all the .o files)
$(TARGET): $(OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $^

# Pattern rule: how to turn any src/X.cpp into src/X.o
# $< = the first prerequisite (the .cpp file)
# -c = compile only, don't link yet (produces .o, not an executable)
src/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

# "clean" removes generated files so you can rebuild from scratch.
# .PHONY tells make that "clean" isn't a real file to check the timestamp of —
# it's just a command to always run when typed.
.PHONY: all clean
clean:
	rm -f src/*.o $(TARGET)