// Copyright 2026 Khalil Estell and the libhal contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

export module hal.expander:canusb;

import std;

import hal;

namespace hal::expander::inline v2 {
/**
 * @brief CANUSB driver: a CAN transceiver for a CANUSB device on a serial
 * line
 *
 * Use it when a CANUSB device is connected over a serial line. To send a CAN
 * message, the driver converts it into the ASCII command that tells the
 * CANUSB device to send that message on its CAN bus. The device reports each
 * message it receives as a line of ASCII, which the driver converts back into
 * a `hal::can_message`. These are the Lawicel (SLCAN) commands that most
 * USB-to-CAN adapters understand.
 *
 * ```cpp
 * std::array<hal::can_message, 32> receive_buffer{};
 * hal::expander::canusb canusb(serial, receive_buffer, 500 * kHz);
 *
 * canusb.send({ .id = 0x111, .length = 1, .payload = { 0xAA } });
 * ```
 *
 * The device's channel is open, and the driver bus-on, from construction.
 *
 * Messages are read from the serial port's receive buffer when
 * `receive_buffer()` or `receive_count()` is called, so the serial port's
 * buffer has to be large enough to hold what arrives between calls. Bytes it
 * overwrites before they are read are lost, and so are the messages in them.
 * Nothing is received without a call.
 *
 * To run a callback for each message instead, construct a `canusb::interrupt`.
 *
 * Not safe to use from more than one context at a time.
 */
export class canusb final : public hal::can_transceiver
{
public:
  class bus_manager;
  class interrupt;

  /**
   * @brief Create a transceiver for the CANUSB device on a serial port
   *
   * Closes the device's channel, in case an earlier program left it open,
   * sets its baud rate and opens the channel. It ignores what the serial port
   * received before it was made, and reads from then on.
   *
   * @param p_serial - the serial port the device is on, set to the rate the
   * device's own port uses (typically 115,200 baud). It must outlive the
   * driver.
   * @param p_receive_buffer - where received messages go, the oldest
   * overwritten first. It must outlive the driver and hold at least one
   * message.
   * @param p_baud_rate - the CAN bus's baud rate: one of 10, 20, 50, 100, 125,
   * 250, 500 or 800 kHz, or 1 MHz
   * @throws hal::argument_out_of_domain - if `p_receive_buffer` is empty
   * @throws hal::operation_not_supported - if the device has no such rate.
   * Nothing is sent.
   */
  canusb(hal::ref<hal::serial> p_serial [[clang::lifetimebound]],
         std::span<hal::can_message> p_receive_buffer [[clang::lifetimebound]],
         hal::hertz p_baud_rate = 100'000 * mp_units::si::hertz);

  canusb(canusb const&) = delete;
  canusb& operator=(canusb const&) = delete;
  canusb(canusb&&) = delete;
  canusb& operator=(canusb&&) = delete;
  ~canusb() = default;

private:
  static constexpr hal::usize max_line_size = 27;

  hal::hertz driver_baud_rate() override;
  void driver_send(hal::can_message const& p_message) override;
  hal::circular_span<hal::can_message const> driver_receive_buffer() override;
  hal::usize driver_receive_count() override;

  /**
   * @brief Close the channel, set the baud rate and open the channel again
   *
   * The S command only works on a closed channel. The device answers `C` with
   * a bell if the channel was already closed, and replies aren't messages.
   *
   * @throws hal::operation_not_supported - if the device has no such rate.
   * Nothing is sent.
   */
  void reopen(hal::u32 p_hertz);
  /// Takes what the serial port has received since the last call
  void read_serial();
  void accept(hal::byte p_character);

  hal::ref<hal::serial> m_serial;
  std::span<hal::can_message> m_receive_buffer;
  /// Written by the serial port's callback while there's a subscriber
  hal::usize volatile m_receive_count = 0;
  /// How much of what the serial port has received has been read
  hal::usize m_serial_count;
  /// The line being received, without its carriage return. A size above the
  /// buffer's means the line was too long to be a frame.
  std::array<hal::byte, max_line_size> m_line{};
  hal::u8 m_line_size = 0;
  hal::u32 m_baud_rate = 0;
  /// Reads the serial port and reports messages while it has a subscriber.
  /// Null otherwise.
  interrupt* m_interrupt = nullptr;
};

/**
 * @brief The CANUSB device's bus manager: baud rate, filter mode, bus-off
 *
 * Constructed from a `canusb`, which must outlive it.
 *
 * The device has no way to report bus-off or to filter on its own: the filter
 * mode is accepted and ignored, so every message is received, and the bus-off
 * callback is kept and never called. It isn't suitable for anything that needs
 * either.
 */
class canusb::bus_manager final : public hal::can_bus_manager
{
public:
  /// @param p_canusb - the transceiver to manage
  explicit bus_manager(hal::ref<canusb> p_canusb [[clang::lifetimebound]]);
  bus_manager(bus_manager const&) = delete;
  bus_manager& operator=(bus_manager const&) = delete;
  bus_manager(bus_manager&&) = delete;
  bus_manager& operator=(bus_manager&&) = delete;
  ~bus_manager() = default;

private:
  /**
   * @param p_hertz - one of 10,000, 20,000, 50,000, 100,000, 125,000, 250,000,
   * 500,000, 800,000 or 1,000,000
   * Closes the channel, sets the rate and opens the channel again. Messages
   * on the bus while it is closed are missed.
   *
   * @throws hal::operation_not_supported - if the device has no such rate
   */
  void driver_baud_rate(hal::u32 p_hertz) override;
  /// Does nothing: every message is accepted
  void driver_filter_mode(hal::can_message_acceptance p_accept) override;
  /// Keeps the callback. It is never called.
  void driver_on_bus_off(hal::can_bus_off_callback& p_callback) override;
  void driver_clear_bus_off() noexcept override;
  /// Does nothing: the channel is open from construction, and the device
  /// can't report bus-off.
  void driver_bus_on() override;

  hal::ref<canusb> m_canusb;
  hal::can_bus_off_callback* m_bus_off_callback = nullptr;
};

/**
 * @brief Runs a callback for each message that a CANUSB device receives
 *
 * It needs the interrupt of the serial port that the device is on:
 *
 * ```cpp
 * hal::expander::canusb canusb(serial, receive_buffer, 1 * MHz);
 * hal::expander::canusb::interrupt interrupt(canusb, serial_interrupt);
 *
 * auto const subscription = interrupt.on_receive(my_callback, { .id = 0x111 });
 * ```
 *
 * While there's a subscriber, messages are read from the serial port in the
 * serial port's callback, and the subscriber's callback runs from there.
 * Without one, `canusb` reads them when `receive_buffer()` or `receive_count()`
 * is called, as usual. Every message goes in the receive buffer either way,
 * also those that the subscriber's filter doesn't accept.
 *
 * The work grows with the amount of data: up to half of the serial port's
 * receive buffer is converted in one callback.
 *
 * A message that arrives while the callback is being registered can be reported
 * late, together with the next one.
 *
 * A `canusb` has one subscriber at a time, even with several `interrupt`
 * objects.
 */
class canusb::interrupt final : public hal::can_interrupt
{
public:
  /**
   * @param p_canusb - the transceiver whose messages to report. It must
   * outlive this object.
   * @param p_serial_interrupt - the interrupt of the serial port that
   * `p_canusb` uses. It must outlive this object, and support both
   * `hal::serial_event::idle` and `hal::serial_event::high_water`. It's only
   * subscribed to while this object has a subscriber.
   */
  interrupt(hal::ref<canusb> p_canusb [[clang::lifetimebound]],
            hal::ref<hal::serial_interrupt> p_serial_interrupt
            [[clang::lifetimebound]]);
  interrupt(interrupt const&) = delete;
  interrupt& operator=(interrupt const&) = delete;
  interrupt(interrupt&&) = delete;
  interrupt& operator=(interrupt&&) = delete;
  ~interrupt();

private:
  friend class canusb;

  /// Reads the messages when the serial port has received data
  struct serial_callback final : hal::serial_receive_callback
  {
    explicit serial_callback(canusb& p_canusb);
    void callback(hal::serial_event p_events) noexcept override;

    canusb* m_canusb;
  };

  /**
   * @throws hal::subscription_busy - if the canusb or the serial port has a
   * subscriber already
   * @throws hal::operation_not_supported - if the serial port's interrupt
   * can't detect both events
   */
  void driver_on_receive(hal::can_receive_callback& p_callback,
                         hal::can_receive_filter p_filter) override;
  void driver_clear_receive() noexcept override;
  /// Call the callback if its filter accepts the message
  void report(hal::can_message const& p_message);

  hal::ref<canusb> m_canusb;
  hal::ref<hal::serial_interrupt> m_serial_interrupt;
  serial_callback m_serial_callback;
  hal::can_receive_callback* m_callback = nullptr;
  hal::can_receive_filter m_filter{};
  /// Destroyed first, so the serial port stops calling back before the rest
  /// goes away
  hal::subscription m_subscription;
};
}  // namespace hal::expander::inline v2
