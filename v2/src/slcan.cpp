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
import hal.util;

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
adapter::adapter(hal::ref<hal::serial> p_serial,
                 hal::ref<hal::can_transceiver> p_transceiver,
                 hal::ref<hal::can_bus_manager> p_bus_manager,
                 hal::u16 p_version)
  : m_serial(p_serial)
  , m_transceiver(p_transceiver)
  , m_bus_manager(p_bus_manager)
  , m_serial_count(p_serial->receive_count())
  , m_receive_count(p_transceiver->receive_count())
  , m_version(p_version)
{
}

bool adapter::poll()
{
  bool ran = false;

  auto const serial_buffer = m_serial->receive_buffer();
  auto const serial_count = m_serial->receive_count();
  // Unsigned, so it is right across the count's wrap
  if ((serial_count - m_serial_count) > serial_buffer.size()) {
    // The port wrote over bytes that hadn't been read. Read the newest, and
    // mark the line in progress as having lost its beginning.
    m_serial_count = serial_count - serial_buffer.size();
    m_line_size = static_cast<hal::u8>(m_line.size() + 1);
  }

  for (; m_serial_count != serial_count; m_serial_count++) {
    auto const character = serial_buffer[m_serial_count];
    if (character != carriage_return) {
      // One past the buffer's end marks a line too long, or one that lost
      // bytes
      if (m_line_size < m_line.size()) {
        m_line[m_line_size] = character;
        m_line_size++;
      } else {
        m_line_size = static_cast<hal::u8>(m_line.size() + 1);
      }
      continue;
    }

    bool succeeded = false;
    if (m_line_size <= m_line.size()) {
      succeeded = run(std::span<hal::byte const>(m_line).first(m_line_size));
    }
    m_line_size = 0;
    ran = true;

    std::array<hal::byte, 1> const reply{ succeeded ? carriage_return
                                                    : hal::byte{ '\a' } };
    m_serial->write({ reply });
  }

  auto const can_buffer = m_transceiver->receive_buffer();
  auto const can_count = m_transceiver->receive_count();
  // Skip the messages that were overwritten before they could be read
  auto const unread =
    std::min<hal::usize>(can_count - m_receive_count, can_buffer.size());
  m_receive_count = can_count;
  if (m_open) {
    for (auto index = can_count - unread; index != can_count; index++) {
      auto const& message = can_buffer[index];
      if (m_filter.matches(message)) {
        m_serial->write({ encode(message).span() });
      }
    }
  }

  return ran;
}

bool adapter::run(std::span<hal::byte const> p_command)
{
  // A lone carriage return does nothing and succeeds. Hosts send a few to
  // clear any partial command.
  if (p_command.empty()) {
    return true;
  }

  auto const arguments = p_command.subspan(1);
  switch (p_command[0]) {
    case 'V': {
      frame_text text;
      writer out(text);
      out.character('V');
      out.hex<4>(m_version);
      m_serial->write({ text.span() });
      return true;
    }
    case 'S': {
      if (m_open or (arguments.size() != 1) or (arguments[0] < '0') or
          (arguments[0] > '8')) {
        return false;
      }
      return apply_baud_rate(baud_rates[arguments[0] - '0']);
    }
    case 's':
      return not m_open and set_bit_timing(arguments);
    case 'M':
    case 'm': {
      if (m_open or arguments.empty() or (arguments.size() > 8)) {
        return false;
      }
      auto const value = hex_number(arguments);
      if (not value) {
        return false;
      }
      (p_command[0] == 'M' ? m_filter.id : m_filter.mask) = *value;
      return true;
    }
    case 'O': {
      if (m_open) {
        return false;
      }
      try {
        m_bus_manager->bus_on();
      } catch (hal::timed_out const&) {
        // The controller never got the chance to reset
        return false;
      }
      // Report only the messages that arrive from now on
      m_receive_count = m_transceiver->receive_count();
      m_open = true;
      return true;
    }
    case 'C': {
      if (not m_open) {
        return false;
      }
      m_open = false;
      return true;
    }
    case 'F':
      return m_open and status_flags();
    case 't':
    case 'T':
    case 'r':
    case 'R':
      return m_open and transmit(p_command);
    default:
      return false;
  }
}

/**
 * `sxxyy`: BTR0 and BTR1 of an SJA1000 with a 16 MHz clock, as on the CANUSB.
 * The bit rate is 16 MHz / (2 * (BRP + 1) * (3 + TSEG1 + TSEG2)), so `s031C`
 * is 125 kHz. The CAN controller picks its own timing for that rate, so the
 * sample point and jump width aren't copied.
 */
bool adapter::set_bit_timing(std::span<hal::byte const> p_arguments)
{
  constexpr hal::u32 oscillator_hertz = 16'000'000;
  constexpr auto baud_rate_prescaler = hal::bit_mask::from<0, 5>();
  constexpr auto time_segment_1 = hal::bit_mask::from<0, 3>();
  constexpr auto time_segment_2 = hal::bit_mask::from<4, 6>();

  if (p_arguments.size() != 4) {
    return false;
  }
  auto const btr0 = hex_number(p_arguments.first(2));
  auto const btr1 = hex_number(p_arguments.last(2));
  if (not btr0 or not btr1) {
    return false;
  }

  auto const prescaler = hal::bit_extract<baud_rate_prescaler>(*btr0) + 1;
  auto const quanta = 3 + hal::bit_extract<time_segment_1>(*btr1) +
                      hal::bit_extract<time_segment_2>(*btr1);
  return apply_baud_rate(oscillator_hertz / ((2 * prescaler) * quanta));
}

bool adapter::apply_baud_rate(hal::u32 p_hertz)
{
  try {
    m_bus_manager->baud_rate(p_hertz);
  } catch (hal::operation_not_supported const&) {
    // The CAN controller can't make this rate
    return false;
  } catch (hal::timed_out const&) {
    // The bus never went idle for the controller to stop and change it
    return false;
  }
  return true;
}

bool adapter::status_flags()
{
  hal::u8 status = 0;

  // Bit 0: the receive buffer is full of messages not yet reported
  auto const unreported = m_transceiver->receive_count() - m_receive_count;
  if (unreported >= m_transceiver->receive_buffer().size()) {
    status |= 1U << 0U;
  }
  // Bit 1 (transmit FIFO full) stays clear: send() waits for room instead of
  // queueing. The SJA1000 error bits (2, 3, 5, 6 and 7) have no
  // hal::can_bus_manager equivalent and stay clear too.

  frame_text text;
  writer out(text);
  out.character('F');
  out.hex<2>(status);
  m_serial->write({ text.span() });
  return true;
}

bool adapter::transmit(std::span<hal::byte const> p_frame)
{
  auto const message = decode(p_frame);
  if (not message) {
    return false;
  }
  try {
    m_transceiver->send(*message);
  } catch (hal::timed_out const&) {
    // No other node acknowledged the messages waiting to go out
    return false;
  } catch (hal::operation_not_permitted const&) {
    // Bus-off. Closing and opening the channel rejoins the bus.
    return false;
  }
  return true;
}
}  // namespace hal::expander::slcan
