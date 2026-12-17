#include "ir_input.h"

#include <IRrecv.h>
#include <IRutils.h>
#include <driver/gpio.h>

#include "config.h"
#include "log.h"

namespace {

constexpr uint16_t kCaptureBufferSize = 1024;
constexpr uint8_t kFrameTimeoutMs = 15;

IRrecv receiver(IR_PIN, kCaptureBufferSize, kFrameTimeoutMs, true);
decode_results results;
// The last RC5/RC6 frame (toggle bit cleared) and its toggle bit.
IrCode lastToggleCode{};
uint64_t lastToggleBit = 0;

// RC5 and RC6 flip a toggle bit on every new button press. Strip it so a button maps to
// one code, but remember it so a quick second press is not mistaken for a held button.
uint64_t toggleMask(const IrCode& code) {
  switch (code.protocol) {
    case decode_type_t::RC5:
    case decode_type_t::RC5X:
      return 1ULL << 11;
    case decode_type_t::RC6:
      return code.bits == 36 ? 1ULL << 15 : 1ULL << 16;
    default:
      return 0;
  }
}

}  // namespace

namespace ir {

void begin() {
  receiver.setUnknownThreshold(12);
  receiver.enableIRIn();
  // enableIRIn() makes the pin a plain input. Bare receivers have their own pull-up, but
  // ready-made IR "eye" cables are often open collector and rely on the host for it.
  gpio_pullup_en((gpio_num_t)IR_PIN);  // only the pull-up; leaves the decoder's interrupt alone
  logf("[ir] receiver on GPIO%d\n", IR_PIN);
}

bool poll(IrEvent& event) {
  if (!receiver.decode(&results)) return false;
  event.code.protocol = results.decode_type;
  event.code.bits = results.bits;
  event.code.value = results.value;
  event.repeat = results.repeat;
  event.toggled = false;
  uint64_t mask = toggleMask(event.code);
  if (mask) {
    uint64_t toggleBit = event.code.value & mask;
    event.code.value &= ~mask;
    // Only the same code with a flipped bit is a new press. The Harmony sends each command as
    // three frames; a garbled middle frame (e.g. "RC6 27 bit") used to reset the comparison,
    // so the third frame looked like a second press and a toggle key such as Power was sent
    // twice.
    event.toggled = event.code == lastToggleCode && toggleBit != lastToggleBit;
    lastToggleCode = event.code;
    lastToggleBit = toggleBit;
  }
  return true;
}

String describe(const IrCode& code) {
  if (!code.valid()) return String();
  return typeToString((decode_type_t)code.protocol) + " " + code.bits + " bit 0x" +
         uint64ToString(code.value, 16);
}

bool decoded(const IrCode& code) { return code.protocol != decode_type_t::UNKNOWN; }

}  // namespace ir
