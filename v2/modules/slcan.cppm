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

namespace hal::expander::slcan {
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
 * @brief A Lawicel (SLCAN) adapter: runs the commands a host sends over a
 * serial port on a CAN bus
 *
 * This is the device side of the protocol that `hal::expander::canusb`
 * speaks as the host. It turns a serial port and a CAN bus into a USB-to-CAN
 * adapter, such as the CANUSB.
 *
 * Each command is a line ending in a carriage return. The adapter answers a
 * command that succeeds with `\r`, after any text the command returns, and
 * one that fails or isn't supported with a bell (`\a`).
 *
 * | Command               | Channel | Does | | --------------------- | -------
 * | ---------------------------------------- | | `Sn`                  | Closed
 * | Set baud rate `baud_rates[n]`            | | `sxxyy`               | Closed
 * | Set the baud rate from SJA1000 BTR0/BTR1 | | `Mxxxxxxxx`           | Closed
 * | Set the acceptance code                  | | `mxxxxxxxx`           | Closed
 * | Set the acceptance mask                  | | `O`                   | Closed
 * | Open the channel, rejoining the bus      | | `C`                   | Open
 * | Close the channel                        | | `F`                   | Open
 * | Return the status flags as `Fxx`         | | `t`, `T`, `r` and `R` | Open
 * | Send a frame, as `decode()` reads it     | | `V`                   | Any |
 * Return the version as `Vxxxx`            |
 *
 * While the channel is open, each message the transceiver receives is sent
 * to the host as a frame, as `encode()` writes it.
 *
 * The acceptance filter is applied in software, to standard and extended IDs
 * alike: a message is reported when `(id & mask) == (code & mask)`. Unlike
 * the SJA1000's mask, a set mask bit means "must match". The default mask, 0,
 * reports every message.
 *
 * Usage:
 *
 * ```cpp
 * hal::expander::slcan::adapter adapter(serial, can, can_bus_manager);
 *
 * while (true) {
 *   adapter.poll();
 *   hal::sleep_for(1ms);
 * }
 * ```
 *
 * Commands and messages are read from the serial port's and the
 * transceiver's receive buffers by `poll()`, so both buffers have to be large
 * enough to hold what arrives between calls. Bytes and messages they
 * overwrite before they are read are lost. A command that lost bytes is
 * answered with a bell.
 *
 * Not safe to use from more than one context at a time.
 */
export class adapter final
{
public:
  /**
   * @brief Make an adapter, with its channel closed
   *
   * It ignores what the serial port and the transceiver received before it
   * was made, and reads from then on.
   *
   * @param p_serial - the serial port the host is on. It must outlive the
   * adapter.
   * @param p_transceiver - the CAN bus to send and receive on. It must outlive
   * the adapter.
   * @param p_bus_manager - the same CAN bus's manager, for the baud rate and
   * bus-off. It must outlive the adapter.
   * @param p_version - what the `V` command returns, as four hexadecimal
   * digits
   */
  adapter(hal::ref<hal::serial> p_serial [[clang::lifetimebound]],
          hal::ref<hal::can_transceiver> p_transceiver [[clang::lifetimebound]],
          hal::ref<hal::can_bus_manager> p_bus_manager [[clang::lifetimebound]],
          hal::u16 p_version = 0);

  /**
   * @brief Run the commands that have arrived, then report the messages
   * received
   *
   * Call it often. Each call runs every whole command the serial port has
   * received since the last call, then, while the channel is open, sends the
   * host each message the transceiver has received since then.
   *
   * @return true - if it ran at least one command
   */
  bool poll();

private:
  bool run(std::span<hal::byte const> p_command);
  bool set_bit_timing(std::span<hal::byte const> p_arguments);
  bool apply_baud_rate(hal::u32 p_hertz);
  bool status_flags();
  bool transmit(std::span<hal::byte const> p_frame);

  hal::ref<hal::serial> m_serial;
  hal::ref<hal::can_transceiver> m_transceiver;
  hal::ref<hal::can_bus_manager> m_bus_manager;
  /// How much of what the serial port has received has been read
  hal::usize m_serial_count;
  /// How many of the transceiver's messages have been reported or skipped
  hal::usize m_receive_count;
  /// Which received messages are reported
  hal::can_receive_filter m_filter{};
  /// The line being received, without its carriage return. A size above the
  /// buffer's means the line was too long, or lost bytes.
  std::array<hal::byte, max_frame_size> m_line{};
  hal::u8 m_line_size = 0;
  hal::u16 m_version;
  bool m_open = false;
};
}  // namespace hal::expander::slcan
