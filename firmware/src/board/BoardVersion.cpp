#include "board/BoardVersion.h"

#include "main.h"

namespace board {

static bool pa3With(uint32_t pull) {
    GPIO_InitTypeDef pin = {};
    pin.Pin = GPIO_PIN_3;
    pin.Mode = GPIO_MODE_INPUT;
    pin.Pull = pull;
    HAL_GPIO_Init(GPIOA, &pin);
    HAL_Delay(1);
    return HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_3) == GPIO_PIN_SET;
}

BoardPin readBoardPin() {
    BoardPin p;
    p.up = pa3With(GPIO_PULLUP);
    p.down = pa3With(GPIO_PULLDOWN);
    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_3);   // analog, no pull: as it was
    return p;
}

}  // namespace board
