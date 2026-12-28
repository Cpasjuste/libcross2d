//
// Dreamcast: native PowerVR renderer
//

#ifndef C2D_PVR_RENDERER_H
#define C2D_PVR_RENDERER_H

#include "cross2d/skeleton/renderer.h"

namespace c2d {

    class PVRTexture;

    class PVRRenderer : public Renderer {

    public:

        explicit PVRRenderer(const Vector2f &size = Vector2f(0, 0));

        ~PVRRenderer() override;

        void draw(VertexArray *vertexArray, const Transform &transform, Texture *texture) override;

        void clear() override;

        void flip(bool draw = true, bool inputs = true) override;

        void setBlending(bool enable) override { m_blending = enable; }

        void setScreenArea(const FloatRect &area) override;

    protected:

        void initPVR();

    private:

        // what a polygon header depends on
        struct State {
            pvr_ptr_t vram = nullptr;
            uint32_t format = 0;
            Vector2i size;
            Texture::Filter filter = Texture::Filter::Linear;

            bool operator==(const State &s) const {
                return vram == s.vram && format == s.format && size == s.size
                       && filter == s.filter;
            }
        };

        // polygons headers and vertices of a frame (32 bytes each), sent to the gpu by flip
        struct List {
            pvr_vertex_t *data = nullptr;
            size_t size = 0, capacity = 0;
            State state;
            // a new header is needed
            bool dirty = true;
        };

        static bool reserve(List *list, size_t count);

        void setState(List *list, const State &state);

        bool isFullScreen(const VertexArray *vertexArray, const Transform &transform);

        void tint(const Color &color);

        static void tint(List *list, const Color &color);

        static void submit(pvr_list_t type, const List &list);

        // the depth follows the drawing order: the opaque content can be sent first, and
        // the gpu doesn't spend any time on what it hides (translucent content included)
        List m_opaque, m_translucent;
        float m_depth = 1;
        bool m_blending = true;
        Color m_background;
        float m_left = 0, m_top = 0, m_scaleX = 1, m_scaleY = 1;
    };
}

#endif //C2D_PVR_RENDERER_H
