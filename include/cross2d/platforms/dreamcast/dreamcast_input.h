//
// Created by cpasjuste on 11/01/17.
//

#ifndef DREAMCAST_INPUT_H
#define DREAMCAST_INPUT_H

#include "cross2d/skeleton/input.h"

namespace c2d {

    class DCInput : public Input {

    public:
        DCInput();

        Player *update() override;

        int waitButton(int player = 0) override;

    protected:
        Vector2f getAxisState(const Player &player, int xAxis, int yAxis) override;

        int getButtonState(const Player &player, int button) override;

        int getKeyState(int key) override;

        Vector2f getTouch() override;

    private:
        struct Controller {
            int port;
            int unit;
            cont_state_t state;
        };

        void updateControllers();

        Controller m_controllers[PLAYER_MAX]{};
    };
}

#endif //DREAMCAST_INPUT_H
