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
}  // namespace hal::expander::slcan
