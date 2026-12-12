
CXX = g++
CXXFLAGS = -O2 -Wall -I../include -I../libs/imgui -I../libs/imgui/backends
ifeq ($(OS),Windows_NT)
    # Windows (MSYS2 UCRT64 terminal)
    LDFLAGS = -lglfw3 -lopengl32 -lgdi32
else ifeq ($(shell uname -s),Darwin)
    # macOS (brew install glfw glm). Apple's compiler needs C++17 asked for,
    # and -Wno-deprecated quiets it about compiling gl.c as C++
    BREW := $(shell brew --prefix)
    CXXFLAGS += -std=c++17 -Wno-deprecated -I$(BREW)/include
    LDFLAGS = -L$(BREW)/lib -lglfw -framework OpenGL
else
    # Linux / WSL
    LDFLAGS = -pg -lglfw -ldl -lGL -lX11 -lXxf86vm -lXcursor -lXinerama
endif

IMGUI_SRC = \
    ../libs/imgui/imgui.cpp \
    ../libs/imgui/imgui_draw.cpp \
    ../libs/imgui/imgui_tables.cpp \
    ../libs/imgui/imgui_widgets.cpp \
    ../libs/imgui/backends/imgui_impl_glfw.cpp \
    ../libs/imgui/backends/imgui_impl_opengl3.cpp



# the golf game (reuses the window setup, sphere model loader and glad)
GOLF_SRC = golf_main.cpp golf.cpp golf_render.cpp clubs.cpp online.cpp accounts.cpp render.cpp parseobj.cpp gl.c $(IMGUI_SRC)

all: golf editor

$(TARGET): $(SRC)
	$(CXX) $(CXXFLAGS) $(SRC) -o $(TARGET) $(LDFLAGS)

golf: $(GOLF_SRC) ../include/golf.h ../include/golf_render.h ../include/clubs.h ../include/online.h ../include/accounts.h
	$(CXX) $(CXXFLAGS) $(GOLF_SRC) -o golf $(LDFLAGS)

# browser version (WebAssembly), built with Emscripten's em++. The website's Docker
# build runs this for you; to run it yourself you need Emscripten and GLM's headers.
# web/include comes first so <glad/gl.h> finds the web stand-in instead of glad.
# --preload-file bundles files the game opens into golf.data, at the same paths.
# -lwebsocket.js is the browser WebSocket the online two player mode uses (online.cpp).
GLM_INCLUDE ?= /opt/glm
WEB_FONT ?= /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf
WEB_SRC = golf_main.cpp golf.cpp golf_render.cpp clubs.cpp online.cpp accounts.cpp render.cpp parseobj.cpp $(IMGUI_SRC)
WEB_FLAGS = -O2 -Wall -std=c++17 -I../web/include -I../include -I../libs/imgui -I../libs/imgui/backends \
    -isystem $(GLM_INCLUDE) -sUSE_GLFW=3 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sALLOW_MEMORY_GROWTH -lwebsocket.js \
    --preload-file sphere2.obj \
    --preload-file ../data/pro_club_distances.csv@/data/pro_club_distances.csv \
    --preload-file $(WEB_FONT)@$(WEB_FONT)

web: $(WEB_SRC) ../include/golf.h ../include/golf_render.h ../include/clubs.h ../include/online.h ../include/accounts.h
	mkdir -p ../web/build
	em++ $(WEB_FLAGS) $(WEB_SRC) -o ../web/build/golf.js

# level editor for designing holes (just for you, not part of the game)
EDITOR_SRC = editor_main.cpp golf.cpp golf_render.cpp golf_tools.cpp render.cpp parseobj.cpp gl.c $(IMGUI_SRC)

editor: $(EDITOR_SRC) ../include/golf.h ../include/golf_render.h ../include/golf_tools.h
	$(CXX) $(CXXFLAGS) -std=c++17 $(EDITOR_SRC) -o editor $(LDFLAGS)

clean:
	rm -f $(TARGET) golf editor $(TARGET).exe golf.exe editor.exe
