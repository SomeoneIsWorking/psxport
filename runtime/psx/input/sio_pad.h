// sio_pad.h — class Sio0 — the controller port (SIO0, 0x1F801040-0x1F80104F) and the device on it,
// owned by Game (`c->game->sio`, back-pointer wired in Game()). Register decode is io_peripherals.h;
// the behaviour is here.
// Modelled as hardware: Crash Bash drives SIO0 from its own C0-patched pad engine.
//
// What the guest sees: it selects the port (CTRL bit 1), clocks command bytes into DATA and, for
// each byte the device acknowledges, gets the /ACK interrupt — JOY_STAT bit 9 plus I_STAT bit 7
// when CTRL bit 12 enables it. Drivers poll either one; Crash Bash's polls I_STAT through its own
// 0x1F801070 pointer and acknowledges by writing bit 7 as 0.
//
// The device side is one DualShock in slot 1: address 0x01, command 0x42, then the standard
// 0xFF / 0x41 / 0x5A / buttons-lo / buttons-hi response, active-low, from Game::pad. It powers up
// digital; in analog mode the ID is 0x73 and the four stick bytes follow the buttons. A driver switches
// it the way libpad does, through the configuration commands (psx-spx, "Controllers - Configuration
// Commands"): 0x43 enters and leaves configuration mode (ID 0xF3, six data bytes a reply), 0x44 sets
// digital or analog, 0x45/0x46/0x47/0x4C identify the pad, 0x4D maps the rumble motors. A title whose
// pad reads come from host-filled buffers declares the analog packet instead (GameRuntime::analogPad).
// The final byte is NOT acknowledged — that is how a driver learns the transfer ended. Nothing answers
// any other address (a memory card is 0x81), so an unmodelled exchange reads back as a floating bus and
// a missing ACK, which is what absent hardware does.
//
// A transfer is NOT instantaneous, because the one driver measured cannot work if it is: it sends a
// byte, waits out a short fixed delay, CLEARS I_STAT bit 7, and only then waits for the /ACK of the
// byte it already sent. An ack raised inside the DATA write is destroyed by that clear and the next
// byte's wait times out. dataWrite() derives the two deadlines and names the window the guest's own
// delay and timeout leave for them.
#pragma once
#include <array>
#include <cstdint>
class Game;

class Sio0 {
public:
  Game *game = nullptr;
  uint16_t mode = 0;
  uint16_t ctrl = 0;
  uint16_t baud = 0;
  int rx = -1;                   // byte the device shifted back, -1 = RX FIFO empty
  int pos = -1;                  // bytes exchanged with the addressed device, -1 = none addressed
  bool irq = false;              // JOY_STAT bit 9: enabled /ACK interrupt request, acked by CTRL bit 4
  uint64_t rxReadyTicks = 0;     // when the byte finishes shifting into the RX FIFO
  uint64_t ackTicks = 0;         // when /ACK arrives, 0 = the device is not going to acknowledge
  uint64_t ackPulseEndTicks = 0; // when JOY_STAT bit 7 returns low after the /ACK pulse

  // The DualShock's own state: its mode, the command of the exchange in progress and the bytes sent with it.
  bool padAnalog = false;
  bool padConfig = false;
  uint8_t padCommand = 0;
  std::array<uint8_t, 6> padParams{};
  // Power-on: no motor mapped to any byte.
  static constexpr std::array<uint8_t, 6> kRumbleMapOff{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  std::array<uint8_t, 6> rumbleMap = kRumbleMapOff;

  // The device answers with the Game's pad buttons, at the Game's emulated CPU clock.
  void dataWrite(uint32_t byte);
  uint32_t dataRead();
  void ctrlWrite(uint16_t v);
  uint32_t status();
  // Fold a due /ACK into JOY_STAT bit 9 + I_STAT bit 7. Called from every I_STAT and JOY_STAT
  // access, so no poll can miss the edge regardless of which register the driver watches.
  void service();

private:
  uint64_t now() const;
  // One byte's transfer time in CPU ticks, from JOY_BAUD and the JOY_MODE baud-rate factor.
  uint64_t byteTicks() const;
  // Byte `step` of the reply to the exchange's command (0 the ID, 1 the 0x5A marker), and the reply's length.
  uint8_t replyByte(uint32_t step) const;
  uint32_t replyLength() const;
  bool sendsAnalog() const;
  // The command's effect, once its last byte is exchanged.
  void finishCommand();
};
