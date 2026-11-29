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

module hal.expander;

import std;

import hal;

import :slcan;

namespace hal::expander::slcan {
namespace {
constexpr std::string_view hex_digits = "0123456789ABCDEF";

constexpr hal::u32 standard_id_mask = 0x7FF;
constexpr hal::u32 extended_id_mask = 0x1FFF'FFFF;
constexpr hal::usize standard_id_digits = 3;
constexpr hal::usize extended_id_digits = 8;
constexpr hal::u8 max_length = 8;

constexpr hal::byte carriage_return = '\r';

/// Appends hexadecimal digits of a value, most significant first
class writer
{
public:
  explicit writer(frame_text& p_text)
    : m_text(p_text)
  {
  }

  void character(char p_character)
  {
    m_text.characters[m_text.size++] = static_cast<hal::byte>(p_character);
  }

  /// Appends `Digits` digits of `p_value`
  template<hal::usize Digits>
  void hex(hal::u32 p_value)
  {
    for (hal::usize digit = Digits; digit > 0; digit--) {
      auto const shift = static_cast<hal::u32>((digit - 1) * 4);
      character(hex_digits[(p_value >> shift) & 0xFU]);
    }
  }

private:
  frame_text& m_text;
};

/// The value of a hexadecimal digit, either case
std::optional<hal::u32> hex_value(hal::byte p_character)
{
  if ((p_character >= '0') and (p_character <= '9')) {
    return p_character - '0';
  }
  if ((p_character >= 'A') and (p_character <= 'F')) {
    return (p_character - 'A') + 10U;
  }
  if ((p_character >= 'a') and (p_character <= 'f')) {
    return (p_character - 'a') + 10U;
  }
  return std::nullopt;
}

/// Reads the digits of `p_digits` as a hexadecimal number
std::optional<hal::u32> hex_number(std::span<hal::byte const> p_digits)
{
  hal::u32 value = 0;
  for (auto const character : p_digits) {
    auto const digit = hex_value(character);
    if (not digit) {
      return std::nullopt;
    }
    value = (value << 4U) | *digit;
  }
  return value;
}
}  // namespace

frame_text encode(hal::can_message const& p_message)
{
  frame_text text;
  writer out(text);
  auto const length = std::min(p_message.length, max_length);

  if (p_message.extended) {
    out.character(p_message.remote_request ? 'R' : 'T');
    out.hex<extended_id_digits>(p_message.id & extended_id_mask);
  } else {
    out.character(p_message.remote_request ? 'r' : 't');
    out.hex<standard_id_digits>(p_message.id & standard_id_mask);
  }
  out.hex<1>(length);

  if (not p_message.remote_request) {
    for (hal::usize index = 0; index < length; index++) {
      out.hex<2>(p_message.payload[index]);
    }
  }
  out.character(static_cast<char>(carriage_return));
  return text;
}

std::optional<hal::can_message> decode(std::span<hal::byte const> p_line)
{
  if (p_line.empty()) {
    return std::nullopt;
  }

  hal::can_message message;
  switch (p_line[0]) {
    case 't':
      break;
    case 'T':
      message.extended = true;
      break;
    case 'r':
      message.remote_request = true;
      break;
    case 'R':
      message.extended = true;
      message.remote_request = true;
      break;
    default:
      return std::nullopt;
  }

  auto const id_digits =
    message.extended ? extended_id_digits : standard_id_digits;
  // The kind, the ID and the length
  auto const header_size = 1 + id_digits + 1;
  if (p_line.size() < header_size) {
    return std::nullopt;
  }

  auto const id = hex_number(p_line.subspan(1, id_digits));
  auto const length = hex_value(p_line[header_size - 1]);
  if (not id or not length or (*length > max_length)) {
    return std::nullopt;
  }
  if (*id > (message.extended ? extended_id_mask : standard_id_mask)) {
    return std::nullopt;
  }
  message.id = *id;
  message.length = static_cast<hal::u8>(*length);

  // A remote frame has no data bytes
  auto const data_size = message.remote_request ? 0U : message.length * 2U;
  if (p_line.size() != (header_size + data_size)) {
    return std::nullopt;
  }

  for (hal::usize index = 0; index < (data_size / 2); index++) {
    auto const byte = hex_number(p_line.subspan(header_size + (index * 2), 2));
    if (not byte) {
      return std::nullopt;
    }
    message.payload[index] = static_cast<hal::byte>(*byte);
  }
  return message;
}
}  // namespace hal::expander::slcan
