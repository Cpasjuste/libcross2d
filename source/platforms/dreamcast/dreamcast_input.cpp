//
// Created by cpasjuste on 11/01/17.
//

#include "cross2d/c2d.h"

using namespace c2d;

// analog triggers (0-255) are "pressed" above this value
#define TRIGGER_THRESHOLD 100

DCInput::DCInput() : Input() {
    for (int i = 0; i < PLAYER_MAX; i++) {
        m_players[i].id = i;
        m_players[i].data = &m_controllers[i];
    }
    updateControllers();
}

static maple_device_t *getController(int port, int unit) {
    maple_device_t *dev = maple_enum_dev(port, unit);
    return dev && (dev->info.functions & MAPLE_FUNC_CONTROLLER) ? dev : nullptr;
}

// controllers can be plugged and unplugged at any time, in any port
void DCInput::updateControllers() {
    // a player keeps its controller until it's unplugged
    for (auto &player: m_players) {
        auto data = (Controller *) player.data;
        if (player.enabled && !getController(data->port, data->unit)) {
            printf("Joystick[%i] disconnected...\n", player.id);
            player.enabled = false;
            // disabled players are not updated: release everything
            player.buttons = 0;
            player.lx.value = player.ly.value = player.rx.value = player.ry.value = 0;
        }
    }

    // new controllers go to the first players without controller
    for (int port = 0; port < MAPLE_PORT_COUNT; port++) {
        for (int unit = 0; unit < MAPLE_UNIT_COUNT; unit++) {
            if (!getController(port, unit)) continue;
            Player *available = nullptr;
            bool used = false;
            for (auto &player: m_players) {
                auto data = (Controller *) player.data;
                if (!player.enabled) {
                    if (!available) available = &player;
                } else if (data->port == port && data->unit == unit) {
                    used = true;
                }
            }
            if (!used && available) {
                auto data = (Controller *) available->data;
                data->port = port;
                data->unit = unit;
                available->enabled = true;
                printf("Joystick[%i] enabled (port %c)...\n", available->id, 'A' + port);
            }
        }
    }

    // the state is freed by an interrupt when a controller is unplugged: use a copy
    for (auto &player: m_players) {
        auto data = (Controller *) player.data;
        data->state = {};
        if (player.enabled) {
            const irq_mask_t irq = irq_disable();
            auto state = (cont_state_t *) maple_dev_status(maple_enum_dev(data->port, data->unit));
            if (state) data->state = *state;
            irq_restore(irq);
        }
    }
}

Input::Player *DCInput::update() {
    updateControllers();
    return Input::update();
}

Vector2f DCInput::getAxisState(const Player &player, int xAxis, int yAxis) {
    const cont_state_t &state = ((Controller *) player.data)->state;

    return {(float) (xAxis == KEY_JOY_AXIS_LX ? state.joyx : state.joy2x),
            (float) (yAxis == KEY_JOY_AXIS_LY ? state.joyy : state.joy2y)};
}

int DCInput::getButtonState(const Player &player, int button) {
    const cont_state_t &state = ((Controller *) player.data)->state;

    // 999: unmapped button (see KEY_JOY_*_DEFAULT in c2d.h)
    if (button <= 0 || button == 999) return 0;

    // the triggers of a standard controller are not buttons
    if (button == KEY_JOY_LT_DEFAULT && state.ltrig > TRIGGER_THRESHOLD) return 1;
    if (button == KEY_JOY_RT_DEFAULT && state.rtrig > TRIGGER_THRESHOLD) return 1;

    // button is a CONT_* mask
    return (state.buttons & button) ? 1 : 0;
}

int DCInput::getKeyState(int key) {
    return 0;
}

Vector2f DCInput::getTouch() {
    return {};
}

int DCInput::waitButton(int player) {
    // TODO
    return -1;
}
