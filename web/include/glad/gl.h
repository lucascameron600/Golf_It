// Stand-in for glad, used only by the web (Emscripten) build.
//
// The desktop build loads OpenGL through glad (include/glad/gl.h + src/gl.c).
// In a browser there is nothing to load: WebGL 2 is OpenGL ES 3.0, and
// Emscripten already provides its functions. The web build puts web/include
// first on the include path, so every #include <glad/gl.h> lands here instead.
#ifndef GOLF_WEB_GLAD_STANDIN_H
#define GOLF_WEB_GLAD_STANDIN_H

#include <GLES3/gl3.h>

// render.cpp checks this succeeded; in the browser it always does
#define gladLoadGL(loader) 1

#endif
