#include "midi/MidiPort.h"

#include "main.h"

namespace midi {

static void setUp(USART_TypeDef* port, GPIO_TypeDef* gpio, uint32_t pin, uint32_t function, IRQn_Type interrupt,
                  uint32_t fifo) {
    GPIO_InitTypeDef to = {};
    to.Pin = pin;
    to.Mode = GPIO_MODE_AF_OD;
    to.Pull = GPIO_NOPULL;
    to.Speed = GPIO_SPEED_FREQ_LOW;
    to.Alternate = function;
    HAL_GPIO_Init(gpio, &to);

    constexpr uint32_t kBaud = 31250;
    port->CR1 = 0;   // whatever the bootloader left: the rest can only be set while it is off
    port->CR2 = 0;   // one stop bit
    port->CR3 = USART_CR3_HDSEL;
    port->PRESC = 0;
    port->BRR = (HAL_RCC_GetPCLK2Freq() + kBaud / 2) / kBaud;
    port->CR1 = fifo | USART_CR1_TE | USART_CR1_RE;   // 8 bits, no parity
    port->CR1 = fifo | USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
    HAL_NVIC_SetPriority(interrupt, 2, 0);
    HAL_NVIC_EnableIRQ(interrupt);
}

void setUpPorts() {
    __HAL_RCC_USART16910_CONFIG(RCC_USART16910CLKSOURCE_D2PCLK2);
    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_USART6_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    // In with the FIFO: a byte lasts 320 us and an audio block can keep the interrupt out for longer, which would lose
    // bytes of a long SysEx.
    setUp(USART1, MIDI_RX_GPIO_Port, MIDI_RX_Pin, GPIO_AF7_USART1, USART1_IRQn, USART_CR1_FIFOEN);
    setUp(USART6, MIDI_TX_GPIO_Port, MIDI_TX_Pin, GPIO_AF7_USART6, USART6_IRQn, 0);
}

}   // namespace midi
