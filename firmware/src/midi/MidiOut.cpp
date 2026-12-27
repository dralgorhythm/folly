#include "midi/MidiOut.h"

#include "main.h"
#include "midi/MidiOutRing.h"

namespace midi {

OutStats outStats;

// 1 KB: ~0.3 s of notes. The reserve holds the note-off of every note that can be out.
static OutRing<1024> ring(kNoteOffReserve);

// On while there is something to send. The audio interrupt preempts this one and may queue a message between the check
// and the clear, so look at the ring again after the clear.
extern "C" void USART6_IRQHandler() {
    if (!(USART6->ISR & USART_ISR_TXE_TXFNF) || !(USART6->CR1 & USART_CR1_TXEIE_TXFNFIE)) return;
    uint8_t b;
    if (!ring.take(b)) {
        ATOMIC_CLEAR_BIT(USART6->CR1, USART_CR1_TXEIE_TXFNFIE);
        __DMB();
        if (!ring.take(b)) return;
        ATOMIC_SET_BIT(USART6->CR1, USART_CR1_TXEIE_TXFNFIE);
    }
    USART6->TDR = b;
    ++outStats.bytes;
}

void startOut() {
    ATOMIC_CLEAR_BIT(USART6->CR1, USART_CR1_TE | USART_CR1_RE);
    ATOMIC_SET_BIT(USART6->CR1, USART_CR1_TE);
}

bool send(const uint8_t* bytes, int n) {
    if (n <= 0 || !ring.put(bytes, (uint32_t)n)) return false;
    ATOMIC_SET_BIT(USART6->CR1, USART_CR1_TXEIE_TXFNFIE);
    return true;
}

#if DBOY_AUDIO_AHEAD
void holdOut() { ring.hold(true); }
uint32_t outMark() { return ring.head(); }
void releaseOut(uint32_t mark) {
    ring.release(mark);
    ATOMIC_SET_BIT(USART6->CR1, USART_CR1_TXEIE_TXFNFIE);   // with nothing there the interrupt turns itself off again
}
#endif

}   // namespace midi
