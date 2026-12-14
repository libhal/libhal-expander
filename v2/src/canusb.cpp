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

import :canusb;
import :slcan;

namespace hal::expander {
namespace {
constexpr hal::byte carriage_return = '\r';

struct baud_command
{
  hal::u32 baud_rate;
  char digit;
};

/// The Lawicel `S` command's digit for each rate
constexpr std::array<baud_command, 9> baud_commands{ {
  { .baud_rate = 10'000, .digit = '0' },
  { .baud_rate = 20'000, .digit = '1' },
  { .baud_rate = 50'000, .digit = '2' },
  { .baud_rate = 100'000, .digit = '3' },
  { .baud_rate = 125'000, .digit = '4' },
  { .baud_rate = 250'000, .digit = '5' },
  { .baud_rate = 500'000, .digit = '6' },
  { .baud_rate = 800'000, .digit = '7' },
  { .baud_rate = 1'000'000, .digit = '8' },
} };

/// "Sn\r": set the rate to the one that digit stands for
/// @throws hal::operation_not_supported - if the device has no such rate
std::array<hal::byte, 3> baud_rate_command(hal::u32 p_hertz,
                                           void const* p_instance)
{
  auto const command =
    std::ranges::find(baud_commands, p_hertz, &baud_command::baud_rate);
  if (command == baud_commands.end()) {
    throw hal::operation_not_supported(p_instance);
  }
  return { static_cast<hal::byte>('S'),
           static_cast<hal::byte>(command->digit),
           carriage_return };
}
}  // namespace

canusb::canusb(hal::ref<hal::serial> p_serial,
               std::span<hal::can_message> p_receive_buffer,
               hal::hertz p_baud_rate)
  : m_serial(p_serial)
  , m_receive_buffer(p_receive_buffer)
  , m_serial_count(p_serial->receive_count())
  , m_baud_rate(p_baud_rate.numerical_value_in(mp_units::si::hertz))
{
  if (p_receive_buffer.empty()) {
    throw hal::argument_out_of_domain(this);
  }
  auto const set_rate = baud_rate_command(m_baud_rate, this);

  // "C\r": close the channel, which the S command needs. The device answers
  // with a bell if it was already closed, and replies aren't messages.
  std::array const close{ static_cast<hal::byte>('C'), carriage_return };
  m_serial->write({ close });
  m_serial->write({ set_rate });
}

hal::hertz canusb::driver_baud_rate()
{
  return m_baud_rate * mp_units::si::unit_symbols::Hz;
}

void canusb::driver_send(hal::can_message const& p_message)
{
  if (not m_open) {
    throw hal::operation_not_permitted(this);
  }
  m_serial->write({ slcan::encode(p_message).span() });
}

hal::circular_span<hal::can_message const> canusb::driver_receive_buffer()
{
  read_serial();
  return std::span<hal::can_message const>(m_receive_buffer);
}

hal::usize canusb::driver_receive_count()
{
  read_serial();
  return m_receive_count;
}

void canusb::read_serial()
{
  auto const buffer = m_serial->receive_buffer();
  auto const count = m_serial->receive_count();

  // Unsigned, so it is right across the count's wrap
  auto unread = count - m_serial_count;
  if (unread > buffer.size()) {
    // The port wrote over bytes that hadn't been read. Read the newest, and
    // start a new line: the one in progress lost its beginning.
    m_serial_count = count - buffer.size();
    m_line_size = 0;
    unread = buffer.size();
  }

  for (hal::usize index = 0; index < unread; index++) {
    accept(buffer[m_serial_count + index]);
  }
  m_serial_count = count;
}

void canusb::accept(hal::byte p_character)
{
  if (p_character != carriage_return) {
    // One past the buffer's end marks a line too long to be a frame
    if (m_line_size <= m_line.size()) {
      if (m_line_size < m_line.size()) {
        m_line[m_line_size] = p_character;
      }
      m_line_size++;
    }
    return;
  }

  // The device answers every command with a carriage return or a bell, which
  // aren't frames and are dropped here
  if (m_line_size <= m_line.size()) {
    auto const message =
      slcan::decode(std::span<hal::byte const>(m_line).first(m_line_size));
    if (message) {
      m_receive_buffer[m_receive_count % m_receive_buffer.size()] = *message;
      m_receive_count++;
    }
  }
  m_line_size = 0;
}

canusb::bus_manager::bus_manager(hal::ref<canusb> p_canusb)
  : m_canusb(p_canusb)
{
}

void canusb::bus_manager::driver_baud_rate(hal::u32 p_hertz)
{
  if (m_canusb->m_open) {
    throw hal::operation_not_permitted(this);
  }

  auto const set_rate = baud_rate_command(p_hertz, this);
  m_canusb->m_serial->write({ set_rate });
  m_canusb->m_baud_rate = p_hertz;
}

void canusb::bus_manager::driver_filter_mode(hal::can_message_acceptance)
{
}

void canusb::bus_manager::driver_on_bus_off(
  hal::can_bus_off_callback& p_callback)
{
  if (m_bus_off_callback != nullptr) {
    throw hal::subscription_busy(this);
  }
  m_bus_off_callback = &p_callback;
}

void canusb::bus_manager::driver_clear_bus_off() noexcept
{
  m_bus_off_callback = nullptr;
}

void canusb::bus_manager::driver_bus_on()
{
  if (m_canusb->m_open) {
    return;
  }

  // "O\r": open the channel
  std::array const text{ static_cast<hal::byte>('O'), carriage_return };
  m_canusb->m_serial->write({ text });
  m_canusb->m_open = true;
}
}  // namespace hal::expander
