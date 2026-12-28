//
// Created by cpasjuste on 21/11/16.
//

#ifdef __GL1__

// GLdc doesn't like mixing blend and non blend textures
//#define BLEND_TEST 1
//#define __GL1_IMMEDIATE__ 1

#include "cross2d/c2d.h"

using namespace c2d;

GLRenderer::GLRenderer(const Vector2f &size) : Renderer(size) {
    printf("GL1Renderer\n");
    m_shaderList = (ShaderList *) new ShaderList();
}

void GLRenderer::initGL() {
    printf("GL vendor   : %s\n", glGetString(GL_VENDOR));
    printf("GL renderer : %s\n", glGetString(GL_RENDERER));
    printf("GL version  : %s\n", glGetString(GL_VERSION));

    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);

#ifndef BLEND_TEST
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
#endif

    setScreenArea(m_screenArea);
}

void GLRenderer::setScreenArea(const FloatRect &area) {
    Renderer::setScreenArea(area);

    const FloatRect screen = getScreenProjection();
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(screen.left, screen.left + screen.width, screen.top + screen.height, screen.top, 0.0f, 1.0f);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

void GLRenderer::draw(VertexArray *vertexArray, const Transform &transform, Texture *texture) {
    Vertex *vertices;
    size_t vertexCount;

    if (vertexArray == nullptr || vertexArray->getVertexCount() < 1) {
        //printf("GLRenderer::draw: no vertices\n");
        return;
    }

    vertices = vertexArray->getVertices()->data();
    vertexCount = vertexArray->getVertexCount();

    const float *matrix = transform.getMatrix();
    if (transform == Transform::Identity) {
        glLoadIdentity();
    } else if (matrix[3] != 0 || matrix[7] != 0) {
        // perspective: vertices are exactly on the near plane (z = -w), and a rounding error would clip them.
        // move them between the near and far planes
        float m[16];
        for (int i = 0; i < 16; i++) {
            m[i] = matrix[i];
        }
        m[2] = -0.5f * m[3];
        m[6] = -0.5f * m[7];
        m[14] = -0.5f * m[15];
        glLoadMatrixf(m);
    } else {
        glLoadMatrixf(matrix);
    }

    auto tex = (GLTexture *) texture;
    if (tex && tex->available) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, tex->m_texID);
#ifndef __GL1_IMMEDIATE__
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
#endif
#if BLEND_TEST
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
#endif
    }
#if BLEND_TEST
    else if (vertices[0].color.a < 255) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
#endif

    GLenum mode = modes[vertexArray->getPrimitiveType()];

#ifdef __GL1_IMMEDIATE__
    const bool textured = tex && tex->available;
    // most of the time all the vertices have the same color: only send it when it changes
    Color color;
    glBegin(mode);
    for (size_t i = 0; i < vertexCount; i++) {
        const Vertex &vertex = vertices[i];
        const Color &c = vertex.color;
        if (i == 0 || c.r != color.r || c.g != color.g || c.b != color.b || c.a != color.a) {
            color = c;
            glColor4ub(c.r, c.g, c.b, c.a);
        }
        if (textured) {
            glTexCoord2f(vertex.texCoords.x, vertex.texCoords.y);
        }
        glVertex2f(vertex.position.x, vertex.position.y);
    }
    glEnd();
#else
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);

    glVertexPointer(2, GL_FLOAT, sizeof(Vertex), &vertices[0].position);
    if (tex && tex->available) {
        glTexCoordPointer(2, GL_FLOAT, sizeof(Vertex), &vertices[0].texCoords);
    }
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vertex), &vertices[0].color);

    glDrawArrays(mode, 0, (GLsizei) vertexCount);

    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
#endif

    if (tex && tex->available) {
#ifndef __GL1_IMMEDIATE__
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
#endif
#if BLEND_TEST
        glDisable(GL_BLEND);
#endif
        glDisable(GL_TEXTURE_2D);
    }
#if BLEND_TEST
    else if (vertices[0].color.a < 255) {
        glDisable(GL_BLEND);
    }
#endif
}

void GLRenderer::setBlending(bool enable) {
    if (enable) {
        glDepthMask(GL_FALSE);
        glEnable(GL_BLEND);
    } else {
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
    }
}

void GLRenderer::clear() {
    glClearColor((float) m_clearColor.r / 255.0f,
                 (float) m_clearColor.g / 255.0f,
                 (float) m_clearColor.b / 255.0f,
                 (float) m_clearColor.a / 255.0f);
    glClearDepth(0.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void GLRenderer::flip(bool draw, bool inputs) {
    // call base class (draw childs)
    Renderer::flip(draw, inputs);
}

GLRenderer::~GLRenderer() {
    printf("~GL1Renderer\n");
}

#endif // __GL1__
