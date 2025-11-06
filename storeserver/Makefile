# Compiler
CC = gcc

# Compiler flags
# -g: Add debugging information
# -Wall: Enable all compiler warnings
# -I: Tell the compiler where to find header files
CFLAGS = -g -Wall -I/usr/include/postgresql -I/usr/include/json-c

# Linker flags (Libraries)
# -lpq: Link PostgreSQL library
# -ljson-c: Link json-c library
# -lpthread: Link pthread library
LIBS = -lpq -ljson-c -lpthread

# The name of the final executable
TARGET = server

# Source files (from your screenshot)
SRCS = server.c db.c cache.c circular_queue.c

# Object files (derived from source files)
OBJS = $(SRCS:.c=.o)

# Default target: build the executable
all: $(TARGET)

# Rule to link the executable
$(TARGET): $(OBJS)
	$(CC) -o $(TARGET) $(OBJS) $(LIBS)

# Rule to compile a .c file into a .o file
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# Target to clean up build files
clean:
	rm -f $(TARGET) $(OBJS)

# Target to run the server, loading .env first
# This uses 'set -a' to export all variables defined in the .env file.
run: all
	@echo "Loading environment variables from .env and starting server..."
	@set -a; \
	if [ -f .env ]; then \
		. ./.env; \
	fi; \
	set +a; \
	./$(TARGET)

.PHONY: all clean run

