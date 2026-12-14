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
constexpr hal::byte bell = '\a';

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
}  // namespace

canusb::canusb(hal::ref<hal::serial> p_serial,
               std::span<hal::can_message> p_receive_buffer,
               hal::hertz p_baud_rate)
  : m_serial(p_serial)
  , m_receive_buffer(p_receive_buffer)
  , m_serial_count(p_serial->receive_count())
{
  if (p_receive_buffer.empty()) {
    throw hal::argument_out_of_domain(this);
  }
  reopen(p_baud_rate.numerical_value_in(mp_units::si::hertz));
}

void canusb::reopen(hal::u32 p_hertz)
{
  auto const command =
    std::ranges::find(baud_commands, p_hertz, &baud_command::baud_rate);
  if (command == baud_commands.end()) {
    throw hal::operation_not_supported(this);
  }

  // "C\r" closes the channel, "Sn\r" sets the rate that digit stands for, and
  // "O\r" opens the channel
  std::array const text{ static_cast<hal::byte>('C'),
                         carriage_return,
                         static_cast<hal::byte>('S'),
                         static_cast<hal::byte>(command->digit),
                         carriage_return,
                         static_cast<hal::byte>('O'),
                         carriage_return };
  m_serial->write({ text });
  m_baud_rate = p_hertz;
}

hal::hertz canusb::driver_baud_rate()
{
  return m_baud_rate * mp_units::si::unit_symbols::Hz;
}

void canusb::driver_send(hal::can_message const& p_message)
{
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
  // The device answers a command that failed with a bell alone, without a
  // carriage return, so a bell ends a line too
  if (p_character == bell) {
    m_line_size = 0;
    return;
  }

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

  // Replies to commands, such as a lone carriage return or `V1013`, aren't
  // frames, so decode() drops them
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
  m_canusb->reopen(p_hertz);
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
}
}  // namespace hal::expander
