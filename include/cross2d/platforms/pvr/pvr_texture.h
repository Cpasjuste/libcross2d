//
// Dreamcast: native PowerVR texture
//

#ifndef C2D_PVR_TEXTURE_H
#define C2D_PVR_TEXTURE_H

#include "cross2d/skeleton/texture.h"

namespace c2d {
    // stored in video memory as:
    // - RGB565 textures: rgb565, linear (fast updates, for videos)
    // - RGBA8 textures: argb4444 twiddled, or rgb565 twiddled for images without transparent pixels
    class PVRTexture : public Texture {
    public:
        explicit PVRTexture(const std::string &path);

        explicit PVRTexture(const unsigned char *buffer, int bufferSize);

        explicit PVRTexture(const Vector2i &size = Vector2i(), Format format = Format::RGBA8);

        ~PVRTexture() override;

        int resize(const Vector2i &size, bool keepPixels = false) override;

        // pixels: if set, a buffer with the same size and pitch as the texture
        void unlock(const uint8_t *pixels = nullptr) override;

        // used by the renderer
        pvr_ptr_t getVram() const { return m_vram; }

        uint32_t getVramFormat() const { return m_vramFormat; }

    private:
        // empty: all the pixels are 0
        int createTexture(bool image, bool empty = false);

        void upload(const uint8_t *pixels, const IntRect &rect);

        bool isOpaque(const uint8_t *pixels, const IntRect &rect) const;

        pvr_ptr_t m_vram = nullptr;
        uint32_t m_vramFormat = 0;
    };
}

#endif //C2D_PVR_TEXTURE_H
