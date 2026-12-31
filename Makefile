CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Isrc -Ibuild
SRCS     := src/main.cpp src/semantic.cpp src/codegen.cpp build/parser.cpp build/lexer.cpp

.PHONY: all demo test clean

all: build/coolc

build/parser.cpp build/parser.hpp: src/parser.yy
	mkdir -p build
	bison -Wcounterexamples -d src/parser.yy -o build/parser.cpp

build/lexer.cpp: src/lexer.l build/parser.hpp
	mkdir -p build
	flex -o build/lexer.cpp src/lexer.l

build/coolc: $(SRCS) src/ast.hpp src/driver.hpp src/semantic.hpp src/codegen.hpp
	g++ $(CXXFLAGS) src/main.cpp src/semantic.cpp src/codegen.cpp build/parser.cpp build/lexer.cpp -o build/coolc

demo: build/coolc
	./build/coolc examples/game_of_life.cl > build/game_of_life.ll
	llc -march=mips -mcpu=mips32 -relocation-model=static -O0 build/game_of_life.ll -o build/game_of_life.raw.s
	python3 tools/to_spim.py build/game_of_life.raw.s > build/game_of_life.s
ifdef SEED
	@printf '%s\n' "$(SEED)" | spim -file build/game_of_life.s | sed '1,/^Loaded:/d'
else
	spim -file build/game_of_life.s
endif

test: build/coolc
	@bash tests/run_all.sh

clean:
	rm -rf build
