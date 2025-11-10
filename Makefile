CC = gcc
CFLAGS = -std=c99 -Wall -g
TARGET = fs_test		
OBJS = file_sys.o main.o

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJS)

file_sys.o: file_sys.c file_sys.h
	$(CC) $(CFLAGS) -c file_sys.c

main.o: main.c file_sys.h
	$(CC) $(CFLAGS) -c main.c

clean:
	rm -f $(OBJS) $(TARGET) disk.img

test: $(TARGET)
	./$(TARGET)

.PHONY: all clean test