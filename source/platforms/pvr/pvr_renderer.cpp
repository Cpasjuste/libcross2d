//
// Dreamcast: native PowerVR renderer.
// vertices are transformed once and stored in the gpu format, then sent with the store queues
//

#ifdef __PVR__

#include "cross2d/c2d.h"

using namespace c2d;

#define VERTEX_BUFFER_SIZE (640 * 1024)
#define LIST_CAPACITY 2048
// depth between two draws: large enough for the precision of the gpu
#define DEPTH_STEP (1.0f + 1.0f / 256)
// closest point to the viewer
#define W_MIN 0.001f

PVRRenderer::PVRRenderer(const Vector2f &size) : Renderer(size) {
    printf("PVRRenderer\n");
    m_shaderList = (ShaderList *) new ShaderList();
}

void PVRRenderer::initPVR() {
    pvr_init_params_t params = {};
    params.opb_sizes[PVR_LIST_OP_POLY] = PVR_BINSIZE_32;
    params.opb_sizes[PVR_LIST_TR_POLY] = PVR_BINSIZE_32;
    params.vertex_buf_size = VERTEX_BUFFER_SIZE;
    params.autosort_disabled = 1;
    params.opb_overflow_count = 2;
    pvr_init(&params);

    setScreenArea(m_screenArea);
}

void PVRRenderer::setScreenArea(const FloatRect &area) {
    Renderer::setScreenArea(area);

    const FloatRect screen = getScreenProjection();
    m_left = screen.left;
    m_top = screen.top;
    m_scaleX = getSize().x / screen.width;
    m_scaleY = getSize().y / screen.height;
}

bool PVRRenderer::reserve(List *list, size_t count) {
    if (list->size + count <= list->capacity) {
        return true;
    }

    const size_t capacity = std::max(list->capacity * 2, std::max(list->size + count, (size_t) LIST_CAPACITY));
    auto *data = (pvr_vertex_t *) memalign(32, capacity * sizeof(pvr_vertex_t));
    if (!data) {
        return false;
    }
    if (list->data) {
        memcpy(data, list->data, list->size * sizeof(pvr_vertex_t));
        free(list->data);
    }
    list->data = data;
    list->capacity = capacity;
    return true;
}

void PVRRenderer::setState(List *list, const State &state) {
    if (!list->dirty && list->state == state) {
        return;
    }
    list->dirty = false;
    list->state = state;

    const pvr_list_t type = list == &m_opaque ? PVR_LIST_OP_POLY : PVR_LIST_TR_POLY;
    pvr_poly_cxt_t context;
    if (state.vram) {
        pvr_poly_cxt_txr(&context, type, (int) state.format, state.size.x, state.size.y, state.vram,
                         state.filter == Texture::Filter::Linear ? PVR_FILTER_BILINEAR : PVR_FILTER_NEAREST);
    } else {
        pvr_poly_cxt_col(&context, type);
    }
    // skip the triangles without surface: the gpu may draw some pixels of them (lines)
    context.gen.culling = PVR_CULLING_SMALL;
    if (type == PVR_LIST_OP_POLY) {
        // the last one is always the visible one. don't compare: the polygons of a draw have the same depth,
        // but the gpu computes slightly different values for each of them, and they would flicker
        context.depth.comparison = PVR_DEPTHCMP_ALWAYS;
        context.depth.write = PVR_DEPTHWRITE_ENABLE;
    } else {
        context.depth.comparison = PVR_DEPTHCMP_GEQUAL;
        context.depth.write = PVR_DEPTHWRITE_DISABLE;
    }
    pvr_poly_compile((pvr_poly_hdr_t *) &list->data[list->size++], &context);
}

// a rectangle with a single color, covering everything
bool PVRRenderer::isFullScreen(const VertexArray *vertexArray, const Transform &transform) {
    const size_t count = vertexArray->getVertexCount();
    const float *m = transform.getMatrix();
    if (count < 4 || count > 8 || m[1] != 0 || m[4] != 0 || m[3] != 0 || m[7] != 0) {
        return false;
    }

    const Color &color = (*vertexArray)[0].color;
    float left = 0, top = 0, right = 0, bottom = 0;
    for (size_t i = 0; i < count; i++) {
        const Vertex &v = (*vertexArray)[i];
        if (v.color != color) {
            return false;
        }
        left = i ? std::min(left, v.position.x) : v.position.x;
        right = i ? std::max(right, v.position.x) : v.position.x;
        top = i ? std::min(top, v.position.y) : v.position.y;
        bottom = i ? std::max(bottom, v.position.y) : v.position.y;
    }

    // every corner must be there, and nothing else (except the center of a fan)
    int corners = 0;
    for (size_t i = 0; i < count; i++) {
        const Vector2f &p = (*vertexArray)[i].position;
        const bool isLeft = p.x == left, isTop = p.y == top;
        if ((isLeft || p.x == right) && (isTop || p.y == bottom)) {
            corners |= 1 << ((isLeft ? 0 : 1) + (isTop ? 0 : 2));
        } else if (i > 0 || vertexArray->getPrimitiveType() != PrimitiveType::TriangleFan) {
            return false;
        }
    }

    // outside of the content: hidden by drawScreenBorders
    return corners == 15
           && left * m[0] + m[12] <= 0 && right * m[0] + m[12] >= getSize().x
           && top * m[5] + m[13] <= 0 && bottom * m[5] + m[13] >= getSize().y;
}

// rounded division by 255, for values up to 255 * 255 (divisions are slow on the sh4)
static inline uint32_t div255(uint32_t value) {
    value += 128;
    return (value + (value >> 8)) >> 8;
}

static inline uint32_t mixColor(uint32_t argb, uint32_t keep, uint32_t r, uint32_t g, uint32_t b) {
    return (argb & 0xff000000)
           | (div255(((argb >> 16) & 0xff) * keep + r) << 16)
           | (div255(((argb >> 8) & 0xff) * keep + g) << 8)
           | div255((argb & 0xff) * keep + b);
}

// same result as a blended full screen rectangle, but free for the gpu: change the colors of what is under it.
// texture color * vertex color * (1 - alpha) + offset color, with offset color = color * alpha
void PVRRenderer::tint(List *list, const Color &color) {
    const uint32_t keep = 255 - color.a;
    const uint32_t r = color.r * color.a, g = color.g * color.a, b = color.b * color.a;
    bool textured = false;

    for (size_t i = 0; i < list->size; i++) {
        pvr_vertex_t *v = &list->data[i];
        if ((v->flags >> 29) != 7) {
            // polygon header
            textured = v->flags & (1 << 3);
            if (textured) {
                // enable offset color
                v->flags |= 1 << 2;
            }
        } else if (textured) {
            v->argb = mixColor(v->argb, keep, 0, 0, 0);
            v->oargb = mixColor(v->oargb, keep, r, g, b);
        } else {
            v->argb = mixColor(v->argb, keep, r, g, b);
        }
    }
}

void PVRRenderer::tint(const Color &color) {
    tint(&m_opaque, color);
    tint(&m_translucent, color);
    const uint32_t keep = 255 - color.a;
    m_background.r = (uint8_t) div255(m_background.r * keep + color.r * color.a);
    m_background.g = (uint8_t) div255(m_background.g * keep + color.g * color.a);
    m_background.b = (uint8_t) div255(m_background.b * keep + color.b * color.a);
    // the next vertices need a new header, without offset color
    m_opaque.dirty = m_translucent.dirty = true;
}

static inline bool isSame(const Vertex &a, const Vertex &b) {
    return a.position.x == b.position.x && a.position.y == b.position.y
           && a.texCoords.x == b.texCoords.x && a.texCoords.y == b.texCoords.y
           && a.color.r == b.color.r && a.color.g == b.color.g && a.color.b == b.color.b && a.color.a == b.color.a;
}

void PVRRenderer::draw(VertexArray *vertexArray, const Transform &transform, Texture *texture) {
    const size_t count = vertexArray ? vertexArray->getVertexCount() : 0;
    if (count < 1) {
        return;
    }

    auto *tex = (PVRTexture *) texture;
    const bool textured = tex && tex->available;
    if (m_blending && !textured && isFullScreen(vertexArray, transform)) {
        tint((*vertexArray)[0].color);
        return;
    }

    const Vertex *v = vertexArray->getVertices()->data();
    bool opaque = !m_blending;
    if (!opaque && (!textured || (tex->getVramFormat() & (7 << 27)) == PVR_TXRFMT_RGB565)) {
        opaque = true;
        for (size_t i = 0; opaque && i < count; i++) {
            opaque = v[i].color.a == 255;
        }
    }
    List *list = opaque ? &m_opaque : &m_translucent;
    // worst case: 4 vertices for a line or a point, and the header
    if (!reserve(list, count * 4 + 1)) {
        return;
    }

    State state;
    if (textured) {
        state.vram = tex->getVram();
        state.format = tex->getVramFormat();
        state.size = tex->getTextureSizePot();
        state.filter = tex->m_filter;
    }
    setState(list, state);

    // local to screen coordinates
    const float *m = transform.getMatrix();
    const bool perspective = m[3] != 0 || m[7] != 0;
    const float left = m_left, top = m_top, scaleX = m_scaleX, scaleY = m_scaleY;
    const float xx = m[0] * scaleX, xy = m[4] * scaleX, x0 = (m[12] - left) * scaleX;
    const float yx = m[1] * scaleY, yy = m[5] * scaleY, y0 = (m[13] - top) * scaleY;

    // in front of everything drawn before.
    // perspective textures need a depth of 1 / w, but the scale doesn't matter: use the next free depth range
    m_depth *= DEPTH_STEP;
    const float depth = m_depth;
    float depthScale = 0;
    if (perspective && textured) {
        float depthMin = 0, depthMax = 0;
        for (size_t i = 0; i < count; i++) {
            const float w = m[3] * v[i].position.x + m[7] * v[i].position.y + m[15];
            if (w >= W_MIN) {
                depthMin = depthMin > 0 ? std::min(depthMin, 1.0f / w) : 1.0f / w;
                depthMax = std::max(depthMax, 1.0f / w);
            }
        }
        if (depthMin <= 0) {
            return;
        }
        depthScale = depth / depthMin;
        m_depth = depthMax * depthScale;
    }

    pvr_vertex_t *out = list->data + list->size;

    auto put = [&](const Vertex &vertex, uint32_t flags) {
        const float x = vertex.position.x, y = vertex.position.y;
        out->flags = flags;
        if (perspective) {
            const float z = 1.0f / (m[3] * x + m[7] * y + m[15]);
            out->x = ((m[0] * x + m[4] * y + m[12]) * z - left) * scaleX;
            out->y = ((m[1] * x + m[5] * y + m[13]) * z - top) * scaleY;
            out->z = depthScale > 0 ? z * depthScale : depth;
        } else {
            out->x = xx * x + xy * y + x0;
            out->y = yx * x + yy * y + y0;
            out->z = depth;
        }
        out->u = vertex.texCoords.x;
        out->v = vertex.texCoords.y;
        out->argb = ((uint32_t) vertex.color.a << 24) | ((uint32_t) vertex.color.r << 16)
                    | ((uint32_t) vertex.color.g << 8) | vertex.color.b;
        out->oargb = 0;
        out++;
    };

    // nothing to see: fully transparent, or (partly) behind the viewer
    auto hidden = [&](const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) {
        if (!opaque && (a.color.a | b.color.a | c.color.a | d.color.a) == 0) {
            return true;
        }
        if (perspective) {
            for (const Vertex *p: {&a, &b, &c, &d}) {
                if (m[3] * p->position.x + m[7] * p->position.y + m[15] < W_MIN) {
                    return true;
                }
            }
        }
        return false;
    };

    auto triangle = [&](const Vertex &a, const Vertex &b, const Vertex &c) {
        if (!hidden(a, b, c, c)) {
            put(a, PVR_CMD_VERTEX);
            put(b, PVR_CMD_VERTEX);
            put(c, PVR_CMD_VERTEX_EOL);
        }
    };

    // triangles: a b c, b c d
    auto quad = [&](const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) {
        if (!hidden(a, b, c, d)) {
            put(a, PVR_CMD_VERTEX);
            put(b, PVR_CMD_VERTEX);
            put(c, PVR_CMD_VERTEX);
            put(d, PVR_CMD_VERTEX_EOL);
        }
    };

    // there are no lines on the pvr: 1 pixel wide quad
    auto line = [&](const Vertex &a, const Vertex &b) {
        const float dx = b.position.x - a.position.x, dy = b.position.y - a.position.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        const Vector2f n = length > 0 ? Vector2f(-dy / length * 0.5f, dx / length * 0.5f) : Vector2f(0.5f, 0);
        Vertex p[4] = {a, a, b, b};
        p[0].position += n;
        p[1].position -= n;
        p[2].position += n;
        p[3].position -= n;
        quad(p[0], p[1], p[2], p[3]);
    };

    switch (vertexArray->getPrimitiveType()) {
        case PrimitiveType::Triangles:
            for (size_t i = 0; i + 2 < count;) {
                const Vertex *t = v + i;
                // most of them are quads made of two triangles: send 4 vertices, not 6
                if (i + 5 < count) {
                    if (isSame(t[3], t[2]) && isSame(t[4], t[1])) {
                        quad(t[0], t[1], t[2], t[5]);
                        i += 6;
                        continue;
                    } else if (isSame(t[3], t[1]) && isSame(t[5], t[2])) {
                        quad(t[0], t[1], t[2], t[4]);
                        i += 6;
                        continue;
                    } else if (isSame(t[3], t[1]) && isSame(t[4], t[2])) {
                        quad(t[0], t[1], t[2], t[5]);
                        i += 6;
                        continue;
                    } else if (isSame(t[3], t[0]) && isSame(t[4], t[2])) {
                        quad(t[1], t[0], t[2], t[5]);
                        i += 6;
                        continue;
                    }
                }
                triangle(t[0], t[1], t[2]);
                i += 3;
            }
            break;

        case PrimitiveType::TriangleStrip:
            if (!perspective) {
                // a repeated vertex links two strips: send them separately, without the empty triangles
                for (size_t first = 0, i = 0; i < count; i++) {
                    if (i == count - 1 || isSame(v[i], v[i + 1])) {
                        for (size_t j = first; i - first >= 2 && j <= i; j++) {
                            put(v[j], j == i ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX);
                        }
                        first = i + 1;
                    }
                }
            } else {
                for (size_t i = 0; i + 2 < count; i++) {
                    triangle(v[i], v[i + 1], v[i + 2]);
                }
            }
            break;

        case PrimitiveType::TriangleFan: {
            size_t i = 1;
            for (; i + 2 < count; i += 2) {
                quad(v[i], v[i + 1], v[0], v[i + 2]);
            }
            if (i + 1 < count) {
                triangle(v[0], v[i], v[i + 1]);
            }
            break;
        }

        case PrimitiveType::Quads:
            for (size_t i = 0; i + 3 < count; i += 4) {
                quad(v[i], v[i + 1], v[i + 3], v[i + 2]);
            }
            break;

        case PrimitiveType::Lines:
            for (size_t i = 0; i + 1 < count; i += 2) {
                line(v[i], v[i + 1]);
            }
            break;

        case PrimitiveType::LineStrip:
            for (size_t i = 0; i + 1 < count; i++) {
                line(v[i], v[i + 1]);
            }
            break;

        case PrimitiveType::Points:
            for (size_t i = 0; i < count; i++) {
                Vertex a = v[i], b = v[i];
                b.position.y += 1;
                line(a, b);
            }
            break;
    }

    list->size = out - list->data;
}

void PVRRenderer::clear() {
    m_opaque.size = m_translucent.size = 0;
    m_opaque.dirty = m_translucent.dirty = true;
    m_depth = 1;
    m_background = m_clearColor;
}

void PVRRenderer::submit(pvr_list_t type, const List &list) {
    if (list.size > 0) {
        pvr_list_begin(type);
        pvr_prim(list.data, list.size * sizeof(pvr_vertex_t));
        pvr_list_finish();
    }
}

void PVRRenderer::flip(bool draw, bool inputs) {
    // call base class (draw childs)
    Renderer::flip(draw, inputs);

    if (draw) {
        pvr_wait_ready();
        pvr_set_bg_color((float) m_background.r / 255.0f, (float) m_background.g / 255.0f,
                         (float) m_background.b / 255.0f);
        pvr_scene_begin();
        submit(PVR_LIST_OP_POLY, m_opaque);
        submit(PVR_LIST_TR_POLY, m_translucent);
        pvr_scene_finish();
    }
}

PVRRenderer::~PVRRenderer() {
    printf("~PVRRenderer\n");
    free(m_opaque.data);
    free(m_translucent.data);
}

#endif // __PVR__
