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

export module hal.expander:slcan;

import std;

import hal;

namespace hal::expander::slcan::inline v2 {
/**
 * @brief The longest frame's text, with its carriage return: `T`, eight ID
 * digits, a length digit, sixteen data digits and `\r`
 */
export constexpr hal::usize max_frame_size = 28;

/// The text of one frame, ready to send
export struct frame_text
{
  /// The characters. Only the first `size` are meaningful.
  std::array<hal::byte, max_frame_size> characters{};
  /// How many characters there are
  hal::u8 size = 0;

  /// @return std::span<hal::byte const> - the characters
  [[nodiscard]] std::span<hal::byte const> span() const
  {
    return std::span(characters).first(size);
  }
};

/**
 * @brief Write a CAN message as a Lawicel (SLCAN) frame
 *
 * The text is `t`, `T`, `r` or `R`, the ID in hexadecimal, the data length
 * as a digit, the data bytes in hexadecimal, and a carriage return:
 *
 * | Frame                 | Text             |
 * | --------------------- | ---------------- |
 * | Standard data frame   | `t1113AABBCC\r`   |
 * | Extended data frame   | `T000001231FF\r`  |
 * | Standard remote frame | `r1112\r`         |
 * | Extended remote frame | `R000001233\r`    |
 *
 * A standard ID is three digits and an extended ID is eight, in upper case. A
 * remote frame has no data bytes, only its length.
 *
 * The ID is cut to the bits its kind has, 11 or 29, and a length above 8 is
 * written as 8, so the text is always a valid frame.
 *
 * @param p_message - the message to write
 * @return frame_text - the frame
 */
export [[nodiscard]] frame_text encode(hal::can_message const& p_message);

/**
 * @brief Read a Lawicel (SLCAN) frame as a CAN message
 *
 * Takes the frame as `encode()` writes it, without the carriage return that
 * ends it. Accepts upper and lower case hexadecimal.
 *
 * @param p_line - the characters of one line
 * @return std::optional<hal::can_message> - the message, or nothing if the line
 * isn't a frame: any other command's reply, such as a lone carriage return or
 * a bell, or a frame that is cut short or has too many characters, a
 * character that isn't a hexadecimal digit, an ID out of range for its kind,
 * or a length above 8.
 */
export [[nodiscard]] std::optional<hal::can_message> decode(
  std::span<hal::byte const> p_line);

/**
 * @brief The baud rates the `S` command selects, by its digit
 *
 * `S0` selects `baud_rates[0]`, 10 kHz, and `S8` selects `baud_rates[8]`,
 * 1 MHz.
 */
export constexpr std::array<hal::u32, 9> baud_rates{
  10'000,  20'000,  50'000,  100'000,   125'000,
  250'000, 500'000, 800'000, 1'000'000,
};

/**
 * @brief The host on the other end of a serial line, as a CAN transceiver
 *
 * This is the device side of the Lawicel (SLCAN) protocol that
 * `hal::expander::canusb` speaks as the host. Sending a message writes it to
 * the host as a frame. Frames the host sends arrive in the receive buffer.
 * Copy messages between this transceiver and a real CAN bus's, both ways, and
 * the device is a USB-to-CAN adapter like the CANUSB:
 *
 * ```cpp
 * std::array<hal::can_message, 32> from_host{};
 * hal::expander::slcan::host host(serial, from_host, bus_manager);
 *
 * auto host_read = host.receive_count();
 * auto bus_read = bus.receive_count();
 * while (true) {
 *   for (auto const count = host.receive_count(); host_read != count;
 *        host_read++) {
 *     bus.send(host.receive_buffer()[host_read]);
 *   }
 *   for (auto const count = bus.receive_count(); bus_read != count;
 *        bus_read++) {
 *     host.send(bus.receive_buffer()[bus_read]);
 *   }
 *   hal::sleep_for(1ms);
 * }
 * ```
 *
 * A real application also skips the messages a receive buffer overwrote
 * before they were read, and catches the exceptions `bus.send()` throws when
 * no node acknowledges a message or the bus is off.
 *
 * This object controls the real bus through the bus manager given to its
 * constructor, so it must be that manager's only user. Nothing else may
 * change the bus's baud rate, filter mode or bus state while it lives.
 *
 * Each command the host sends is a line ending in a carriage return. A
 * command that succeeds is answered with `\r`, after any text it returns, and
 * one that fails or isn't supported with a bell (`\a`).
 *
 * While the channel is closed:
 *
 * - `Sn` sets baud rate `baud_rates[n]`.
 * - `sxxyy` sets the baud rate from SJA1000 registers BTR0 (`xx`) and BTR1
 *   (`yy`).
 * - `Mxxxxxxxx` sets the acceptance code.
 * - `mxxxxxxxx` sets the acceptance mask.
 * - `O` opens the channel, rejoining the bus if it was off.
 *
 * While the channel is open:
 *
 * - `C` closes the channel.
 * - `F` returns the status flags, always `F00`.
 * - `t`, `T`, `r` and `R` put a frame in the receive buffer, as `decode()`
 *   reads it.
 *
 * At any time:
 *
 * - `V` returns the version as `Vxxxx`.
 *
 * A frame is answered with `\r` when it enters the receive buffer, before
 * the application sends it on, as a CANUSB answers when a frame enters its
 * transmit queue. A frame that later fails to send is not reported to the
 * host.
 *
 * `send()` writes a message to the host only while the channel is open and
 * the message passes the acceptance filter: `(id & mask) == (code & mask)`.
 * The filter runs in software, on what the bus's hardware filters let through,
 * which the constructor sets to every message. It compares IDs only, so it
 * applies to standard and extended messages alike. Unlike the SJA1000's mask, a
 * set mask bit means "must match". The default mask, 0, passes every message.
 *
 * Commands are read from the serial port's receive buffer, and answered, when
 * `receive_buffer()` or `receive_count()` is called. The serial port's buffer
 * has to be large enough to hold what arrives between calls. A command that
 * lost bytes because the buffer overran is answered with a bell.
 *
 * Not safe to use from more than one context at a time.
 */
export class host final : public hal::can_transceiver
{
public:
  /**
   * @brief Make a transceiver for the host on a serial port, with the channel
   * closed
   *
   * Sets the bus's baud rate, and lets every message through the bus's
   * hardware filters (`hal::can_message_acceptance::all`), since the
   * acceptance filter is applied in software. It ignores what the serial port
   * received before it was made, and reads from then on.
   *
   * @param p_serial - the serial port the host is on. It must outlive this
   * object.
   * @param p_receive_buffer - where the frames the host sends go, the oldest
   * overwritten first. It must outlive this object and hold at least one
   * message.
   * @param p_bus_manager - the real CAN bus's manager, which the host's `S`,
   * `s` and `O` commands control. This object must be its only user, and it
   * must outlive this object.
   * @param p_baud_rate - the bus's baud rate until the host sets one
   * @param p_version - what the `V` command returns, as four hexadecimal
   * digits
   * @throws hal::argument_out_of_domain - if `p_receive_buffer` is empty
   * @throws hal::operation_not_supported - if the bus can't make
   * `p_baud_rate`
   * @throws hal::timed_out - if the bus manager can't change the baud rate in
   * time
   */
  host(hal::ref<hal::serial> p_serial [[clang::lifetimebound]],
       std::span<hal::can_message> p_receive_buffer [[clang::lifetimebound]],
       hal::ref<hal::can_bus_manager> p_bus_manager [[clang::lifetimebound]],
       hal::hertz p_baud_rate = 100'000 * mp_units::si::hertz,
       hal::u16 p_version = 0);

  host(host const&) = delete;
  host& operator=(host const&) = delete;
  host(host&&) = delete;
  host& operator=(host&&) = delete;
  ~host() = default;

private:
  hal::hertz driver_baud_rate() override;
  void driver_send(hal::can_message const& p_message) override;
  hal::circular_span<hal::can_message const> driver_receive_buffer() override;
  hal::usize driver_receive_count() override;

  /// Runs and answers every whole command received since the last call
  void read_serial();
  /// @return true - if the command succeeded
  bool run(std::span<hal::byte const> p_command);
  bool set_bit_timing(std::span<hal::byte const> p_arguments);
  bool apply_baud_rate(hal::u32 p_hertz);

  hal::ref<hal::serial> m_serial;
  hal::ref<hal::can_bus_manager> m_bus_manager;
  std::span<hal::can_message> m_receive_buffer;
  hal::usize m_receive_count = 0;
  /// How much of what the serial port has received has been read
  hal::usize m_serial_count;
  /// Which messages `send()` writes to the host
  hal::can_receive_filter m_filter{};
  /// The line being received, without its carriage return. A size above the
  /// buffer's means the line was too long, or lost bytes.
  std::array<hal::byte, max_frame_size> m_line{};
  hal::u8 m_line_size = 0;
  /// The baud rate last set on the bus
  hal::u32 m_baud_rate = 0;
  hal::u16 m_version;
  bool m_open = false;
};
}  // namespace hal::expander::slcan::inline v2
