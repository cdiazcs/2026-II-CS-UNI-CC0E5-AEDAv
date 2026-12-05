CXX        := g++
CXXFLAGS   := -std=c++23
THREAD_FLAGS := -pthread
TARGET     := main
STUDIO_SRCS := demos/studio/studio.cpp demos/studio/studio_views.cpp demos/studio/studio_files.cpp demos/studio/studio_containers.cpp demos/studio/studio_bplus.cpp demos/studio/studio_concurrency.cpp demos/studio/studio_bplus_concurrency.cpp demos/studio/studio_bplus_panels.cpp demos/studio/studio_bplus_docs.cpp demos/studio/studio_graph.cpp demos/studio/studio_graph_concurrency.cpp demos/studio/studio_graph_panels.cpp demos/studio/studio_astar.cpp demos/studio/studio_astar_benchmark.cpp visualization/astar_playback.cpp demos/studio/studio_rtree.cpp demos/studio/studio_rtree_benchmark.cpp visualization/rtree_playback.cpp
SRCS       := main.cpp demos.cpp $(STUDIO_SRCS)
HEADERS    := demos.h types.h foreach.h $(shell find algorithms containers demos geometry utilities visualization -name '*.h')
PR_OUT     := tmp/pr_comment.md
PR_SCRIPT  := scripts/gen_pr_comment.sh
DOCS_PORT  ?= 8000

.PHONY: all run demos pr docs clean check vtk vtk-test

all: run

$(TARGET): $(SRCS) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(THREAD_FLAGS) $(SRCS) -o $(TARGET)

run: $(TARGET)
	"$(abspath $(TARGET))"

# Demos adicionales (B+, grafos, A*, R-Tree y VTK) registradas con bandera; ./main --help las lista.
demos: $(TARGET)
	"$(abspath $(TARGET))" --demos

# Reglas del proyecto: sin static_cast, sin final y sin primitivos directos.
check:
	@bash scripts/check_rules.sh

# Visor VTK opcional (visualization/CMakeLists.txt). VTK_DIR apunta a un SDK de VTK 9.5 fuera del sistema.
VTK_BUILD ?= build/vtk
VTK_DIR   ?=
vtk:
	cmake -S visualization -B $(VTK_BUILD) $(if $(VTK_DIR),-DVTK_DIR=$(VTK_DIR))
	cmake --build $(VTK_BUILD) -j$(TEST_JOBS)

vtk-test: vtk
	ctest --test-dir $(VTK_BUILD) --output-on-failure

pr:
	@bash $(PR_SCRIPT) README.md $(PR_OUT)

docs:
	@mkdir -p build/docs
	doxygen Doxyfile
	@echo ""
	@echo "Documentacion generada. Abre: http://localhost:$(DOCS_PORT)"
	@echo "Presiona Ctrl+C para detener el servidor."
	@python3 -m http.server $(DOCS_PORT) -d build/docs/html

# Pruebas unitarias: compila y ejecuta cada tests/*.cpp con sanitizadores; falla al primer error.
TEST_DIR   := tests
TEST_BIN   := build/tests
TEST_SRCS  := $(wildcard $(TEST_DIR)/*.cpp)
TEST_FLAGS := $(CXXFLAGS) -Wall -Wextra -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
# Concurrencia: binario aparte con ThreadSanitizer (incompatible con ASan); falla si TSan reporta algo.
TSAN_SRCS  := $(addprefix $(TEST_DIR)/,btree_concurrency_test.cpp bplus_concurrency_test.cpp graph_concurrency_test.cpp astar_concurrency_test.cpp file_persistence_test.cpp studio_concurrency_test.cpp studio_graph_concurrency_test.cpp)
TSAN_FLAGS := $(CXXFLAGS) -Wall -Wextra -g -O1 -fsanitize=thread -fno-omit-frame-pointer

# Cada caso (compilar + ejecutar) es un objetivo propio y `make test` los corre con TEST_JOBS
# trabajadores (por defecto 1; usar TEST_JOBS=$(nproc) solo con memoria suficiente). La salida
# de cada caso se guarda en build/tests/<caso>.log y se muestra completa al terminar.
TEST_JOBS  ?= 1
ASAN_RUNS  := $(patsubst $(TEST_DIR)/%.cpp,$(TEST_BIN)/%.run,$(TEST_SRCS))
TSAN_RUNS  := $(patsubst $(TEST_DIR)/%.cpp,$(TEST_BIN)/%_tsan.run,$(TSAN_SRCS))

.PHONY: test test-run FORCE

test:
	@mkdir -p $(TEST_BIN)
	@$(MAKE) --no-print-directory -j$(TEST_JOBS) test-run
	@echo "==> Pruebas completadas sin fallos (revise las omisiones)"

test-run: $(ASAN_RUNS) $(TSAN_RUNS)

$(TEST_BIN)/%.run: $(TEST_DIR)/%.cpp FORCE
	@status=0; \
	if $(CXX) $(TEST_FLAGS) $(THREAD_FLAGS) $< $(TEST_EXTRA) -o $(TEST_BIN)/$* > $(TEST_BIN)/$*.log 2>&1; then \
		"$(abspath $(TEST_BIN))/$*" >> $(TEST_BIN)/$*.log 2>&1 || status=$$?; \
		if [ "$$status" -eq 77 ]; then echo "==> OMITIDA: $<"; status=0; fi; \
	else status=$$?; fi; \
	echo "==> $< (ASan+UBSan)"; cat $(TEST_BIN)/$*.log; exit $$status

$(TEST_BIN)/rtree_trace_test.run: TEST_EXTRA := visualization/rtree_playback.cpp
$(TEST_BIN)/astar_trace_test.run: TEST_EXTRA := visualization/astar_playback.cpp
$(TEST_BIN)/studio_test.run: TEST_EXTRA := $(STUDIO_SRCS) demos.cpp
$(TEST_BIN)/studio_concurrency_test.run $(TEST_BIN)/studio_concurrency_test_tsan.run: TEST_EXTRA := demos/studio/studio_concurrency.cpp demos/studio/studio_bplus_concurrency.cpp demos/studio/studio_files.cpp

$(TEST_BIN)/studio_graph_concurrency_test.run $(TEST_BIN)/studio_graph_concurrency_test_tsan.run: TEST_EXTRA := demos/studio/studio_concurrency.cpp demos/studio/studio_graph_concurrency.cpp demos/studio/studio_files.cpp

$(TEST_BIN)/%_tsan.run: $(TEST_DIR)/%.cpp FORCE
	@$(CXX) $(TSAN_FLAGS) $(THREAD_FLAGS) $< $(TEST_EXTRA) -o $(TEST_BIN)/$*_tsan > $(TEST_BIN)/$*_tsan.log 2>&1 && \
	TSAN_OPTIONS="halt_on_error=1 exitcode=66" "$(abspath $(TEST_BIN))/$*_tsan" >> $(TEST_BIN)/$*_tsan.log 2>&1; \
	status=$$?; echo "==> $< (TSan)"; cat $(TEST_BIN)/$*_tsan.log; exit $$status

FORCE:

clean:
	rm -rf $(TARGET) tmp build/docs
	@clear 2>/dev/null || printf "\033c"
