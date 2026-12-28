//
// Created by cpasjuste on 21/11/16.
//

#ifndef DREAMCAST_RENDERER_H
#define DREAMCAST_RENDERER_H

#ifdef __PVR__
#include "cross2d/platforms/pvr/pvr_renderer.h"
#else
#include "cross2d/platforms/gl1/gl_renderer.h"
#endif

namespace c2d {

#ifdef __PVR__
    typedef PVRRenderer DCBaseRenderer;
#else
    typedef GLRenderer DCBaseRenderer;
#endif

    class DCRenderer : public DCBaseRenderer {

    public:

        class Device {
        public:
            enum class Type {
                Sd = 0,
                Hdd = 1
            };

            enum class Format {
                Ext2,
                Fat
            };

            enum class Flag {
                ReadOnly,
                ReadWrite
            };
            std::string path;
            Type type;
            Format format;
            Flag flag;
            bool inited = false;
            bool mounted = false;
        };

        explicit DCRenderer(const Vector2f &size = Vector2f(0, 0));

        ~DCRenderer() override;

        void flip(bool draw = true, bool inputs = true) override;

        void delay(unsigned int ms) override;

        bool mount(Device::Type type, Device::Flag flag);

        void unmount(Device::Type device);

        Device devices[2];
    };
}

#endif // DREAMCAST_RENDERER_H
