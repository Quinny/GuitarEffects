COMPILER = g++

COMPILE_FLAGS = -O3 \
								-Wall -Wextra -Wno-unused-parameter \
								-lpthread \
								-lboost_system \
								-isystem crow/include \
								-std=c++17 \
								-I . \
								-D CROW_DISABLE_STATIC_DIR \
								-isystem cycfi/Q/q_lib/include \
								-isystem cycfi/infra/include

EXTRA_OBJS =

MATPLOT_FLAGS = $(shell python3-config --includes --ldflags 2>/dev/null || echo "-I/usr/include/python3.11 -lpython3.11")

UNAME := $(shell uname)
ARCH := $(shell uname -m)
ifeq ($(UNAME), Linux)
	# GCC complains about some ABI differences in one of the libraries, but it
	# doesn't appear to cause issues.
	COMPILE_FLAGS += -Wno-psabi
	# Linux and OSX spell RtAudio differently for some maddening reason.
	COMPILE_FLAGS += -lrtaudio
	# Linux and OSX link in SDL2 differently
	COMPILE_FLAGS += $(shell sdl2-config --cflags --libs)
endif
ifeq ($(UNAME), Darwin)
	COMPILE_FLAGS += -Wno-enum-constexpr-conversion -Wno-c99-designator \
									 -Wno-deprecated-builtins -Wno-deprecated-declarations -Wno-deprecated-copy \
									 -D_LIBCPP_ENABLE_CXX17_REMOVED_UNARY_BINARY_FUNCTION
	ifeq ($(ARCH), arm64)
		COMPILE_FLAGS += -I/opt/homebrew/include -L/opt/homebrew/lib
		COMPILE_FLAGS += $(shell sdl2-config --cflags --libs)
		COMPILE_FLAGS += -D__MACOSX_CORE__ -framework CoreAudio -framework CoreFoundation
		EXTRA_OBJS += bin/RtAudio.o
	else
		COMPILE_FLAGS += -lrtAudio -lsdl2
	endif
endif

HEADERS = $(wildcard *.h fx/*.h pedals/*.h visualization/*.h web/*.h)

all: makedir record server

makedir:
	mkdir -p bin

bin/RtAudio.o: rtaudio/RtAudio.cpp rtaudio/RtAudio.h | makedir
	${COMPILER} -c rtaudio/RtAudio.cpp -O3 -std=c++17 -w -D__MACOSX_CORE__ -o bin/RtAudio.o

plot: plot.cpp $(HEADERS) $(EXTRA_OBJS) | makedir
	${COMPILER} plot.cpp ${EXTRA_OBJS} ${COMPILE_FLAGS} ${MATPLOT_FLAGS} -o ./bin/plot

server: web/main.cpp $(HEADERS) $(EXTRA_OBJS) | makedir
	${COMPILER} web/main.cpp ${EXTRA_OBJS} ${COMPILE_FLAGS} -o ./bin/server

record: record.cpp $(HEADERS) $(EXTRA_OBJS) | makedir
	${COMPILER} record.cpp ${EXTRA_OBJS} ${COMPILE_FLAGS} -o ./bin/record

run: server
	cd web && ../bin/server

clean:
	rm -rf bin
