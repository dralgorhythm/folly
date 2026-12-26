#include "midi/MidiIn.h"

#include "main.h"
#include "midi/MidiParser.h"

namespace midi {

SpscQueue<64> rxQueue;
Stats stats;

static Parser parser;

void setChannel(uint8_t ch) { parser.setChannel(ch); }

void start() {
    ATOMIC_CLEAR_BIT(USART1->CR1, USART_CR1_TE | USART_CR1_RE);
    ATOMIC_SET_BIT(USART1->CR1, USART_CR1_RE);
    ATOMIC_SET_BIT(USART1->CR3, USART_CR3_EIE);   // a broken or a lost byte interrupts too
    ATOMIC_SET_BIT(USART1->CR1, USART_CR1_RXNEIE_RXFNEIE);
}

static void take(uint8_t b) {
    ++stats.bytes;
    Event e;
    if (parser.feed(b, e)) {
        if (e.type < Type::Clock) ++stats.messages;   // (a clock or a song position is not somebody playing: it does not keep the screen awake)
        rxQueue.push(e);   // a full queue drops the new event and counts it (rxQueue.dropped())
    }
}

// One byte an interrupt: at 31250 baud at most ~3100 a second, which is nothing.
extern "C" void USART1_IRQHandler() {
    const uint32_t is = USART1->ISR, faults = is & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE);
    USART1->ICR = faults;   // (the same bits.) Before the read: that brings up the next byte, with faults of its own
    if (is & USART_ISR_RXNE_RXFNE) take((uint8_t)USART1->RDR);
    if (faults) {
        ++stats.errors;
        parser.reset();   // a corrupted byte may sit in the middle of a message
    }
}

}  // namespace midi
