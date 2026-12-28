//
// Dreamcast: native PowerVR texture
//

#ifdef __PVR__

#include "cross2d/c2d.h"

using namespace c2d;

PVRTexture::PVRTexture(const std::string &path) : Texture(path) {
    available = createTexture(true) == 0;
}

PVRTexture::PVRTexture(const unsigned char *buffer, int bufferSize) : Texture(buffer, bufferSize) {
    available = createTexture(true) == 0;
}

PVRTexture::PVRTexture(const Vector2i &size, Format format) : Texture(size, format) {
    available = createTexture(false, true) == 0;
}

int PVRTexture::createTexture(bool image, bool empty) {
    if (!m_pixels) {
        return -1;
    }

    const int w = m_tex_size_pot.x, h = m_tex_size_pot.y;
    if (w < 8 || h < 8 || w > 1024 || h > 1024) {
        printf("PVRTexture(%p): unsupported size: %ix%i\n", this, w, h);
        return -1;
    }

    m_vram = pvr_mem_malloc(w * h * 2);
    if (!m_vram) {
        printf("PVRTexture(%p): not enough video memory for %ix%i\n", this, w, h);
        return -1;
    }

    const IntRect rect = {0, 0, w, h};
    if (m_format == Format::RGB565) {
        m_vramFormat = PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED;
    } else if (image && isOpaque(m_pixels, rect)) {
        // more colors than argb4444
        m_vramFormat = PVR_TXRFMT_RGB565 | PVR_TXRFMT_TWIDDLED;
    } else {
        m_vramFormat = PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED;
    }
    if (empty) {
        // nothing to convert
        pvr_txr_load(m_pixels, m_vram, w * h * 2);
    } else {
        upload(m_pixels, rect);
    }

    return 0;
}

bool PVRTexture::isOpaque(const uint8_t *pixels, const IntRect &rect) const {
    for (int y = rect.top; y < rect.top + rect.height; y++) {
        const uint8_t *alpha = pixels + y * m_pitch + rect.left * 4 + 3;
        for (int x = 0; x < rect.width; x++, alpha += 4) {
            if (*alpha != 255) {
                return false;
            }
        }
    }
    return true;
}

// bits of the x and y positions in the address of a twiddled pixel: they are interleaved (y first),
// and the remaining bits of the largest side come last
static void getTwiddleMasks(int w, int h, uint32_t *maskX, uint32_t *maskY) {
    *maskX = *maskY = 0;
    for (uint32_t bit = 1; w > 1 || h > 1;) {
        if (h > 1) {
            *maskY |= bit;
            bit <<= 1;
            h >>= 1;
        }
        if (w > 1) {
            *maskX |= bit;
            bit <<= 1;
            w >>= 1;
        }
    }
}

// spread the bits of a position in a mask
static uint32_t twiddle(uint32_t value, uint32_t mask) {
    uint32_t result = 0;
    for (; mask && value; value >>= 1) {
        const uint32_t bit = mask & -mask;
        if (value & 1) {
            result |= bit;
        }
        mask ^= bit;
    }
    return result;
}

void PVRTexture::upload(const uint8_t *pixels, const IntRect &rect) {
    const int w = m_tex_size_pot.x, h = m_tex_size_pot.y;
    const bool full = rect.left == 0 && rect.top == 0 && rect.width == w && rect.height == h;

    if (m_format == Format::RGB565) {
        if (full && m_pitch == w * 2) {
            pvr_txr_load(pixels, m_vram, w * h * 2);
            return;
        }
        for (int y = rect.top; y < rect.top + rect.height; y++) {
            const auto *src = (const uint16_t *) (pixels + y * m_pitch) + rect.left;
            volatile uint16_t *dst = (uint16_t *) m_vram + y * w + rect.left;
            for (int x = 0; x < rect.width; x++) {
                dst[x] = src[x];
            }
        }
        return;
    }

    // the video memory is slow to write pixel by pixel: prepare large updates in ram
    uint16_t *buffer = full ? (uint16_t *) memalign(32, w * h * 2) : nullptr;
    volatile uint16_t *dst = buffer ? buffer : (uint16_t *) m_vram;
    const bool rgb565 = (m_vramFormat & (7 << 27)) == PVR_TXRFMT_RGB565;

    uint32_t maskX, maskY;
    getTwiddleMasks(w, h, &maskX, &maskY);
    const uint32_t startX = twiddle(rect.left, maskX);
    uint32_t ty = twiddle(rect.top, maskY);
    for (int y = rect.top; y < rect.top + rect.height; y++) {
        const uint8_t *src = pixels + y * m_pitch + rect.left * 4;
        uint32_t tx = startX;
        for (int x = 0; x < rect.width; x++, src += 4) {
            dst[tx | ty] = rgb565 ? ((src[0] >> 3) << 11) | ((src[1] >> 2) << 5) | (src[2] >> 3)
                                  : ((src[3] >> 4) << 12) | ((src[0] >> 4) << 8) | (src[1] & 0xf0) | (src[2] >> 4);
            // next position: carry through the bits which are not in the mask
            tx = (tx - maskX) & maskX;
        }
        ty = (ty - maskY) & maskY;
    }

    if (buffer) {
        pvr_txr_load(buffer, m_vram, w * h * 2);
        free(buffer);
    }
}

void PVRTexture::unlock(const uint8_t *pixels) {
    if (!m_vram) {
        return;
    }

    const uint8_t *src = pixels ? pixels : m_pixels;
    if (m_format == Format::RGBA8 && (m_vramFormat & (7 << 27)) == PVR_TXRFMT_RGB565
        && !isOpaque(src, m_unlock_rect)) {
        // the image has transparent pixels now
        m_vramFormat = PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED;
        upload(m_pixels, {0, 0, m_tex_size_pot.x, m_tex_size_pot.y});
    }
    upload(src, m_unlock_rect);
}

int PVRTexture::resize(const Vector2i &size, bool keepPixels) {
    if (size == m_tex_size || size.x < 1 || size.y < 1) {
        return -1;
    }

    const Vector2i pot = {Utility::pow2(size.x), Utility::pow2(size.y)};
    const int pitch = pot.x * m_bpp;
    auto *data = (uint8_t *) malloc(pitch * pot.y);
    if (!data) {
        return -1;
    }
    memset(data, 0, pitch * pot.y);
    if (keepPixels && m_pixels) {
        for (int y = 0; y < std::min(size.y, m_tex_size.y); y++) {
            memcpy(data + y * pitch, m_pixels + y * m_pitch, std::min(size.x, m_tex_size.x) * m_bpp);
        }
    }

    free(m_pixels);
    m_pixels = data;
    m_pitch = pitch;
    m_tex_size = size;
    m_tex_size_pot = pot;
    m_unlock_rect = {0, 0, size.x, size.y};
    if (m_vram) {
        pvr_mem_free(m_vram);
        m_vram = nullptr;
    }
    available = createTexture(false) == 0;
    setSize({(float) size.x, (float) size.y});
    setTextureRect(m_unlock_rect);

    return available ? 0 : -1;
}

PVRTexture::~PVRTexture() {
    if (m_vram) {
        pvr_mem_free(m_vram);
    }
}

#endif // __PVR__
