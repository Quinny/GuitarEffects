COMPILER = g++

COMPILE_FLAGS = -O3 \
								-Wall -Wextra -Wno-unused-parameter \
								-lpthread \
								-lboost_system \
								-I crow/include \
								-std=c++17 \
								-I . \
								-D CROW_DISABLE_STATIC_DIR \
								-I cycfi/Q/q_lib/include \
								-I cycfi/infra/include

EXTRA_SRCS =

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
	COMPILE_FLAGS += -Wno-enum-constexpr-conversion -Wno-c99-designator -D_LIBCPP_ENABLE_CXX17_REMOVED_UNARY_BINARY_FUNCTION
	ifeq ($(ARCH), arm64)
		COMPILE_FLAGS += -I/opt/homebrew/include -L/opt/homebrew/lib
		COMPILE_FLAGS += $(shell sdl2-config --cflags --libs)
		COMPILE_FLAGS += -D__MACOSX_CORE__ -framework CoreAudio -framework CoreFoundation
		EXTRA_SRCS += rtaudio/RtAudio.cpp
	else
		COMPILE_FLAGS += -lrtAudio -lsdl2
	endif
endif

HEADERS = $(wildcard *.h fx/*.h pedals/*.h visualization/*.h web/*.h)

all: makedir record server

makedir:
	mkdir -p bin

plot: plot.cpp $(HEADERS) makedir
	${COMPILER} plot.cpp ${EXTRA_SRCS} ${COMPILE_FLAGS} ${MATPLOT_FLAGS} -o ./bin/plot

server: web/main.cpp $(HEADERS) makedir
	${COMPILER} web/main.cpp ${EXTRA_SRCS} ${COMPILE_FLAGS} -o ./bin/server

record: record.cpp $(HEADERS) makedir
	${COMPILER} record.cpp ${EXTRA_SRCS} ${COMPILE_FLAGS} -o ./bin/record

run: server
	cd web && ../bin/server

clean:
	rm -rf bin
